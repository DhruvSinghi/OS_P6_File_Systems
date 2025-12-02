#define FUSE_USE_VERSION 30
#include <stdint.h>
#include <stdio.h>
#include <errno.h>
#include <fcntl.h>
#include <unistd.h>
#include "wfs.h"
#include <sys/mman.h>
#include <sys/stat.h>
#include <libgen.h>
#include <stdlib.h>
#include <fuse.h>
#include <assert.h>
#include <string.h>
#include <ctype.h>
#include <time.h>

#define MIN(X, Y) ((X) < (Y) ? (X) : (Y))

/* --------------------------------------------------------------------------
 * CS537 P6 Filesystem Project Starter
 *
 * You will implement the mini WFS filesystem in FOUR STAGES:
 *  1. FILE IT UP           : Basic filesystem (superblock, inode alloc, data blocks,
 *                            create files/directories, read/write, readdir, unlink).
 *  2. Show me the Big Picture : statfs reporting global filesystem statistics.
 *  3. Tick Tok Tick Tok    : Correct atime/mtime/ctime handling on operations.
 *  4. Colour Colour ...    : Extended attribute user.color and colored ls output.
 *
 * This file provides the skeleton you must complete. Every TODO marker corresponds
 * to required functionality. Keep code modular; do not monolithically grow one
 * function. You are encouraged to add helper functions and files as needed.
 * --------------------------------------------------------------------------
 */

/* --------------------------- Globals / Mount ------------------------------ */
void *mregion; // mapped disk image
int wfs_error; // last error to return through FUSE

struct color_entry { const char *name; uint8_t code; };
static const struct color_entry color_table[] = {
    {"none",    WFS_COLOR_NONE},
    {"red",     WFS_COLOR_RED},
    {"green",   WFS_COLOR_GREEN},
    {"blue",    WFS_COLOR_BLUE},
    {"yellow",  WFS_COLOR_YELLOW},
    {"magenta", WFS_COLOR_MAGENTA},
    {"cyan",    WFS_COLOR_CYAN},
    {"white",   WFS_COLOR_WHITE},
    {"black",   WFS_COLOR_BLACK},
    {"orange",  WFS_COLOR_ORANGE},
    {"purple",  WFS_COLOR_PURPLE},
    {"gray",    WFS_COLOR_GRAY},
};

int parse_color_name(const char *s, uint8_t *out_code) {
    if (!s || !out_code) return 0;
    char buf[32]; size_t n = 0;
    while (s[n] && n + 1 < sizeof(buf)) { buf[n] = (char)tolower((unsigned char)s[n]); n++; }
    buf[n] = '\0';
    for (size_t i = 0; i < sizeof(color_table)/sizeof(color_table[0]); i++) {
        if (strcmp(buf, color_table[i].name) == 0) { *out_code = color_table[i].code; return 1; }
    }
    return 0;
}

/* Return the color name decorated with ANSI escape codes so terminals
 * show the name itself in that color. Note: this means any consumer
 * of the xattr will receive the escape sequences. If you want raw
 * names for scripting, keep a separate helper returning undecorated
 * names. */
typedef struct { const char *ansi; const char *name; } wfs_color_info;

static inline const wfs_color_info* wfs_color_from_code(uint8_t code) {
    static const wfs_color_info table[] = {
        [WFS_COLOR_NONE]    = { "",               "none"    },
        [WFS_COLOR_RED]     = { "\033[31m",       "red"     },
        [WFS_COLOR_GREEN]   = { "\033[32m",       "green"   },
        [WFS_COLOR_BLUE]    = { "\033[34m",       "blue"    },
        [WFS_COLOR_YELLOW]  = { "\033[33m",       "yellow"  },
        [WFS_COLOR_MAGENTA] = { "\033[35m",       "magenta" },
        [WFS_COLOR_CYAN]    = { "\033[36m",       "cyan"    },
        [WFS_COLOR_WHITE]   = { "\033[37m",       "white"   },
        [WFS_COLOR_BLACK]   = { "\033[30m",       "black"   },
        [WFS_COLOR_ORANGE]  = { "\033[38;5;208m", "orange"  },
        [WFS_COLOR_PURPLE]  = { "\033[35m",       "purple"  },
        [WFS_COLOR_GRAY]    = { "\033[90m",       "gray"    },
    };
    if (code < WFS_COLOR_MAX) return &table[code];
    return &table[WFS_COLOR_NONE];
}


// Helper: strip ANSI color sequences from names (useful when colorizing ls output)
void strip_ansi_codes(const char *in, char *out, size_t out_len)
{
    /*TODO*/

    wfs_color_t color = 1;
    int no_match = 1;
    while(color <= 11)
    {
        printf("Input string: %s\n", in);
        const wfs_color_info* info = wfs_color_from_code(color);
        char* start = strstr(in, info->ansi);
        //printf("Info ansi: %s\n", info->ansi);
        printf("Start: %p \n",start );
        if(start != NULL)
        {
            printf("Entered if condition \n");
            start = start + strlen(info->ansi);

            char*end = strstr(in, "\033[0m");

            out_len = end - start;

            memcpy(out, start, out_len);
            out[out_len] = '\0';
            no_match = 0;
            break;
        }

        color++;
    }
    if(no_match)
    {
        printf("Entered the no-match if codition\n"); 
        strcpy(out, in);
    }
    printf("output string: %s", out);
}

void add_ansi_codes(const char *in, char *out, int inum, int size)
{
    printf("Entered add_ansi_codes for in:%s and inum:%d \n", in, inum);
    struct wfs_inode * inode = retrieve_inode(inum);
    wfs_color_t color = inode->color;
    if(inode->color != WFS_COLOR_NONE){
        const wfs_color_info* info = wfs_color_from_code((uint8_t)color);

        strcpy(out, "");
        strcat(out, info->ansi);
        strcat(out, in);
        strcat(out, "\033[0m\0");
    }
    else
    {
        strcpy(out, in);
    }
    printf("Generated output string: %s\n", out);
}


int get_inode_from_path_rec(char ** argv, int argc, int indx, struct wfs_inode** inode)
{
    struct wfs_sb* sb = (struct wfs_sb*)mregion;
    uint32_t* data_bitmap = (uint32_t*)((char*)mregion + sb->d_bitmap_ptr);

    if(indx >= argc)
    {
        printf("Final inode number: %d\n", (*inode)->num);
        return 0;
    }
    else if(strcmp(argv[indx],".") == 0)
    {
        return get_inode_from_path_rec(argv, argc, indx + 1, inode);
    }
    else
    {
        for(int i = 0; i <= D_BLOCK; i++)
        {
            //printf("inumber: %d\n",(*inode)->num);
            printf("token : %s\n", argv[indx]);
            off_t dir_block = (*inode)->blocks[i];
            //printf("Dir block: %ld\n", dir_block);
            printf("inumber: %d\n",(*inode)->num);
            printf("mode: %u\n", (*inode)->mode);
            
            //printf("I do come here 2\n");
            //off_t dir_block_reg = dir_block/32;
            //TODO: Add region checks.
            //printf("data blk reg: %ld \n", dir_block_reg);
            if(dir_block != 0 && check_bitmap(dir_block, data_bitmap)){ //check if block is in use
                printf("I do come here !!!!!!!!!!!!!\n");
                struct wfs_dentry* entries = (struct wfs_dentry*)((char*)mregion + dir_block);
                for(int j = 0; j < 16; j++){
                    struct wfs_dentry entry = entries[j];
                    if(entry.num == 0)
                    {
                        continue;
                    }
                    printf("I do come here alsoooooooooo !!!!!!!!!!!!!\n");
                    printf("%s\n", entry.name);
                    if(strcmp(entry.name, argv[indx]) == 0)
                    {
                        if(indx + 1 < argc)
                        {
                            if(strcmp(argv[indx+1],"..") == 0)
                            {
                                return get_inode_from_path_rec(argv, argc, indx + 2, inode);
                            }
                        }
                        *inode = retrieve_inode(entry.num);
                        if(*inode == NULL)
                            return -ENOENT;
                        return get_inode_from_path_rec(argv, argc, indx+1, inode);
                    }
                }
            }
        }
        return -ENOENT;
    }
}

int get_inode_from_path(char *path, struct wfs_inode **inode)
{

    /* TODO: Resolve absolute paths by splitting on '/' and walking from the root inode.
     * For each component, scan the current directory's dentries (via data_offset) to find the child inode;
     * on missing component return -ENOENT, otherwise set *inode to the final inode and return 0. */

    //(void)path; (void)inode;
    printf("Entering get inode from path for %s, \n",path);

    //create duplicate to avoid mutation etc.
    char* copy1 = strdup(path);
    char* copy2 = strdup(path);
    *inode = retrieve_inode(0);

    int argc = 0;
    char*token1 = strtok(copy1, "/");
    while(token1 != NULL)
    {
        token1 = strtok(NULL, "/");
        argc++;
    }

    if(argc == 0)
        return 0;
    
    char** argv = (char**)malloc(argc * sizeof(char*));
    char* token2 = strtok(copy2, "/");

    for(int i = 0; i < argc; i++)
    {
        char stripped_token[29];
        strip_ansi_codes(token2, stripped_token, 29);
        argv[i] = strdup(stripped_token);
        token2 = strtok(NULL, "/");
    }

    
    int rv = get_inode_from_path_rec(argv, argc, 0, inode);

    free(copy1);
    free(copy2);
    
    printf("Get inode from path ran and returned: %d\n", rv);
    return rv;
}
void free_bitmap(uint32_t position, uint32_t* bitmap) {
    /*TODO: Clear the bit at 'position' in the bitmap */
    uint32_t one = 1;
    uint32_t bm_region = position/32;
    uint32_t offset = position%32;
    uint32_t mask = ~(one << offset);
    bitmap[bm_region] = (bitmap[bm_region] & mask);
}

int check_bitmap(off_t block_offset, uint32_t* bitmap)
{
    struct wfs_sb* sb = (struct wfs_sb*)(mregion);
    off_t block_number = (block_offset - sb->d_blocks_ptr)/BLOCK_SIZE;
    if(block_number >= 0)
        return (bitmap[block_number/32] >> (block_number%32)) & 0x1;
    else
        return 0;
}

struct wfs_inode *retrieve_inode(int inum) {
    //(void)inum;
    /* TODO:
     * Use superblock fields (i_blocks_ptr, BLOCK_SIZE stride) to compute a pointer to inode 'inum
     * Also validate 'inum' via the inode bitmap before returning. */

    struct wfs_sb* sb = (struct wfs_sb*)mregion;

    uint32_t* inode_bitmap = (uint32_t*)((char*)mregion + sb->i_bitmap_ptr);
    uint32_t bm_region = inum/32;
    
    uint32_t bit = (inode_bitmap[bm_region] >> (inum % 32)) & 0x1;

    if(bit == 1)
    {
        struct wfs_inode * inode = (struct wfs_inode*)((char*)mregion + sb->i_blocks_ptr + BLOCK_SIZE*inum);
        return inode;
    }
    return NULL;
}

ssize_t allocate_block(uint32_t* bitmap, size_t len) {
    for (uint32_t i = 0; i < len; i++) {
        uint32_t bm_region = bitmap[i];
        //printf("bmregion: 0x%08X\n", bm_region);
        if (bm_region == 0xFFFFFFFF) {
            continue;
        }
        for (uint32_t k = 0; k < 32; k++) {
            if (!((bm_region >> k) & 0x1)) { // it is free
                // allocate
                bitmap[i] = bitmap[i] | (0x1 << k);
                printf("allocate block return val:%d\n", k);
                return 32*i + k;
                //return block_region + (BLOCK_SIZE * (32*i + k));
            }
        }
    }
    return -1; // no free blocks found
}

struct wfs_inode *allocate_inode(void) {
    /* TODO: Allocate an inode slot by marking the inode bitmap and return a
     * pointer to the inode block within the mapped image (or NULL on failure). */
    //wfs_error = -ENOSPC;
    //return NULL;

    struct wfs_sb* sb = (struct wfs_sb*)mregion;
    uint32_t* inode_bitmap = (uint32_t*)((char*)mregion + sb->i_bitmap_ptr);

    off_t inumber = allocate_block(inode_bitmap, sb->num_inodes/32);

    printf("New Inumber : %ld \n", inumber);
    if(inumber == -1)
    {

        wfs_error = -ENOSPC;
        return NULL;
    }
    else
    {
        printf("ALLOCATE INODE: Return path \n");
        struct wfs_inode* inode = (struct wfs_inode*)((char*)mregion + sb->i_blocks_ptr + BLOCK_SIZE*inumber);
        //initialize params?
        printf("ALLOCATE INODE: Return path 2 \n");
        inode->num = inumber;
        printf("ALLOCATE INODE: Return path 3 \n");
        return inode;
    }

}

off_t allocate_data_block(void) {
    /* TODO: Use the data bitmap to allocate a free data block and return its
     * on-disk byte OFFSET. Handle error appropriately. */
    //return 0;
    struct wfs_sb* sb = (struct wfs_sb*)mregion;
    uint32_t* data_block_bitmap = (uint32_t*)((char*)mregion + sb->d_bitmap_ptr);

    off_t offset = allocate_block(data_block_bitmap, sb->num_data_blocks/32);
    if(offset == -1)
    {
        return -ENOSPC;
    }
    else
    {
        return sb->d_blocks_ptr + BLOCK_SIZE*offset;
    }

}

void free_inode(struct wfs_inode *inode) {
    //(void)inode;
    /* TODO: Clear the inode bitmap entry and zero the inode block. */
    struct wfs_sb* sb = (struct wfs_sb*)mregion;
    uint32_t* inode_bitmap = (uint32_t*)((char*)mregion + sb->i_bitmap_ptr);
    free_bitmap(inode->num, inode_bitmap);
    memset(inode, 0, sizeof(struct wfs_inode));
    memset(inode->blocks, 0, sizeof(inode->blocks));
}

void free_block(off_t blk_offset) {
    //(void)blk_offset;
    /* TODO: Mark the data block free in the data bitmap and zero it. */
    struct wfs_sb* sb = (struct wfs_sb*)mregion;
    uint32_t* data_blocks_bitmap = (uint32_t*)((char*)mregion + sb->d_bitmap_ptr);
    
    free_bitmap((blk_offset - sb->d_blocks_ptr)/BLOCK_SIZE, data_blocks_bitmap);
    
    char* data_ptr = (char*)mregion + blk_offset;
    memset(data_ptr, 0, BLOCK_SIZE);
}

/* Return pointer to file offset; alloc if requested. Supports direct + single indirect. */
char *data_offset(struct wfs_inode *inode, off_t offset, int alloc) {
    printf("Entered data offset function\n");
    //(void)inode; (void)offset; (void)alloc;
    /*
    - Translate a file byte offset into a location within the on-disk storage.
    - Support the inode’s addressing model (direct blocks plus a single level of indirection).
    - Enforce capacity limits and report errors appropriately.
    - Optionally provision storage for missing pieces when requested.
    - Return a pointer into the mapped image at the resolved location within a block.
    */
    struct wfs_sb* sb = (struct wfs_sb*)mregion;
    uint32_t* data_bitmap = (uint32_t*)((char*)mregion + sb->d_bitmap_ptr);
    off_t* data_blocks = (off_t*)((char*)mregion + sb->d_blocks_ptr);

    //compute block and offset in the block for the file byte.
    printf("Offset from data offset code: %ld\n", offset);
    off_t block_idx = offset / BLOCK_SIZE;
    off_t byte_idx_within_block = offset % BLOCK_SIZE;
    printf("Block Index: %ld\n", block_idx);

    if(block_idx <= D_BLOCK) //Direct mapped block
    {
        //check if block is allocated

        printf("Entered direct block code region\n");
        off_t block_offset;
        block_offset = inode->blocks[block_idx]; //block offset on disk
        printf("Block offset: %ld\n",block_offset);
        if(block_offset != 0 && check_bitmap(block_offset, data_bitmap)) //is block allocated
        {
            printf("Just returned data block at offset: %ld", block_offset);
            return ((char*)mregion + block_offset + byte_idx_within_block);
        }
        else if(alloc == 1) //block is not allocated and alloc is set to 1. 
        {
            off_t new_block_offset = allocate_data_block();
            if(new_block_offset < 0)
            {
                //no free block found.
                printf("Error case\n");
                wfs_error = -ENOSPC;
                return NULL;
            }
            else
            {
                printf("Allocated new data block at offset: %ld", new_block_offset);
                inode->blocks[block_idx] = new_block_offset;
                //inode->size = inode->size + BLOCK_SIZE;
                inode->mtim = time(NULL);
                return ((char*)mregion + new_block_offset + byte_idx_within_block);
            }
        }
        else
        {
            //need to check.
            printf("Capacity=%ld\n", sb->num_data_blocks);
            printf("Error case\n"); 
            wfs_error = -ENOSPC;
            return NULL;    
        }

    }
    else if(((BLOCK_SIZE/8 + D_BLOCK) >= block_idx) && (block_idx > D_BLOCK))
    {
        off_t ind_block_offset = inode->blocks[IND_BLOCK];
        if(ind_block_offset != 0 && check_bitmap(ind_block_offset, data_bitmap)) //is indirect block allocated
        {
            //find the actual data block
            off_t blk_number = (ind_block_offset - sb->d_blocks_ptr)/BLOCK_SIZE;
            off_t actual_block_offset = data_blocks[(BLOCK_SIZE/8)*blk_number + block_idx - D_BLOCK - 1];
            if(actual_block_offset != 0 && check_bitmap(actual_block_offset, data_bitmap)) //check if reached direct block is allocated
            {
                return ((char*)mregion + actual_block_offset + byte_idx_within_block);
            }
            else if(alloc == 1)
            {
                off_t new_block_offset = allocate_data_block();
                if(new_block_offset < 0)
                {
                    //no free block found.
                    wfs_error = -ENOSPC;
                    return NULL;
                }
                else
                {
                    //inode->size = inode->size + BLOCK_SIZE;
                    printf("Creating indirect-direct block at offset: %ld\n", new_block_offset);
                    off_t block_number = (ind_block_offset - sb->d_blocks_ptr)/BLOCK_SIZE;
                    data_blocks[(BLOCK_SIZE/8)*block_number + block_idx - D_BLOCK - 1] = new_block_offset;
                    inode->mtim = time(NULL);
                    return ((char*)mregion + new_block_offset + byte_idx_within_block);
                }
            }
            else
            {
                wfs_error = -ENOSPC;
                return NULL;
            }
        }
        else if(alloc == 1) //indirect block is itself not allocated. 
        {
            printf("Creating the indirect block\n");
            off_t indirect_block_offset = allocate_data_block();
            if(indirect_block_offset < 0)
            {
                wfs_error = -ENOSPC;
                return NULL;
            }
            inode->blocks[IND_BLOCK] = indirect_block_offset;
            memset((char*)mregion + indirect_block_offset, 0, BLOCK_SIZE);
            printf("Creating the indirect block at offset : %ld\n", indirect_block_offset);

            off_t new_direct_block_offset = allocate_data_block();
            if(new_direct_block_offset < 0)
            {
                wfs_error = -ENOSPC;
                return NULL;
            }
            off_t block_number = (indirect_block_offset - sb->d_blocks_ptr)/BLOCK_SIZE;
            data_blocks[(BLOCK_SIZE/8)*block_number + block_idx - D_BLOCK - 1] = new_direct_block_offset;
            printf("Creating the first direct block at offset: %ld\n",new_direct_block_offset);
            //inode->size = inode->size + BLOCK_SIZE;
            inode->mtim = time(NULL);
            return (char*)mregion + new_direct_block_offset + byte_idx_within_block;
        }
        else
        {
            //need to check. 
            printf("Error case 3\n");
            wfs_error = -ENOSPC;
            return NULL;
        }
    }
    else
    {
        //capacity limits
        printf("Error case 4\n");
        wfs_error = -ENOSPC;
        return NULL;
    }

}

void fillin_inode(struct wfs_inode* inode, mode_t mode)
{
    inode->mode = mode;
    inode->uid = getuid();
    inode->gid = getgid();
    inode->size = 0;
    inode->nlinks = 1;
    memset(inode->blocks, 0 , sizeof(inode->blocks));
    /* TODO PART 3: Initialize time fields to now. */
    inode->atim = time(NULL);
    inode->ctim = time(NULL);
    inode->mtim = time(NULL);
    /* TODO PART 4: Initialize color = none. */
    inode->color = WFS_COLOR_NONE;
}

int add_dentry(struct wfs_inode* parent, int num, char* name)
{
   /*TODO: insert dentry if there is an empty slot.
    We will not do indirect blocks with directories*/
    printf("Entered add_dentry\n");

    struct wfs_sb* sb = (struct wfs_sb*)mregion;
    uint32_t* data_bitmap = (uint32_t*)((char*)mregion + sb->d_bitmap_ptr);

    //Go over all allocated blocks looking for holes and if found fill it. 
    for(int i = 0; i < N_BLOCKS; i++)
    {
        //check if block is allocated in the parent
        off_t block_offset = parent->blocks[i];
        printf("block offset: %ld\n", block_offset);
        if(block_offset != 0 && check_bitmap(block_offset, data_bitmap))
        {

            struct wfs_dentry* dir_block = (struct wfs_dentry*)((char*)mregion + block_offset);
            //search for a free entry
            for(int j = 0; j < 16; j++)
            {
                struct wfs_dentry entry = dir_block[j];
                //printf("In Inner for loop block offset: %ld, entry_num: %d, entry_name: %s\n", block_offset, entry.num, entry.name);
                if(entry.num == 0)
                {
                    //printf("Added entry in parent inode: %d for child : %s, inumber: %d \n", parent->num, name, num);
                    dir_block[j].num = num;
                    strcpy(dir_block[j].name, name);
                    //parent->mtim = time(NULL);
                    parent->ctim = time(NULL);
                    return 0;
                }
            }
        }

    }

    //No holes found -> try to allocate a new block. 
    for(int i = 0; i < N_BLOCKS; i++)
    {
        off_t block_offset = parent->blocks[i];
        if(block_offset == 0) //found unallocated block
        {
            printf("Yes that is the one being called\n");
            off_t allocated_blk_offset = allocate_data_block();
            printf("Data block pointer: %ld\n", sb->d_blocks_ptr);
            printf("Allocated block offset: %ld\n", allocated_blk_offset);
            if(allocated_blk_offset < 0)
            {
                return -ENOSPC;
            }

            parent->blocks[i] = allocated_blk_offset;
            parent->size = parent->size + BLOCK_SIZE;
            struct wfs_dentry* new_dir_block = (struct wfs_dentry*)((char*)mregion + allocated_blk_offset);
            new_dir_block[0].num = num;
            strcpy(new_dir_block[0].name, name);
            parent->mtim = time(NULL);
            parent->ctim = time(NULL);
            return 0;
        }
    }

    return -ENOSPC;
}

int remove_dentry(struct wfs_inode *dir, int inum)
{
    /*TODO: Use inode 0 as a "deleted" inode. 
    So any directory entry could be marked as 0 to indicate it is deleted. 
    Removed dentries can result in "holes" in the dentry list, thus it is
    important to use the first available slot in add_dentry() */
    //return 0;

    struct wfs_sb* sb = (struct wfs_sb*)mregion;
    uint32_t* data_bitmap = (uint32_t*)((char*)mregion + sb->d_bitmap_ptr);
    int rv = -ENOENT;

    for(int i = 0; i <= D_BLOCK; i++)
    {
        off_t blk_offset = dir->blocks[i];
        if(blk_offset != 0 && check_bitmap(blk_offset, data_bitmap)) //check if block exists
        {
            struct wfs_dentry* dir_entries = (struct wfs_dentry *)((char*)mregion + blk_offset);
            for(int j = 0; j < 16; j++)
            {
                if(dir_entries[j].num == inum)
                {
                    dir_entries[j].num = 0;
                    dir->ctim = time(NULL);
                    rv = 0;
                }
            }
        }
    }
    //TODO: Once all the entries in a block are gone -> free the block -> ask

    // for(int i = 0; i <= D_BLOCK; i++)
    // {
    //     off_t blk_offset = dir->blocks[i];
    //     int no_valid_entries_found = 1;
    //     if(blk_offset != 0 && ((data_bitmap[blk_offset/32] >> (blk_offset%32)) & 0x1)) //check if block exists
    //     {
    //         struct wfs_dentry* dir_entries = (struct wfs_dentry *)((char*)mregion + sb->d_blocks_ptr + blk_offset*BLOCK_SIZE);
            
    //         for(int j = 0; j < 16; j++)
    //         {
    //             if(dir_entries[j].num != 0)
    //             {
    //                 no_valid_entries_found = 0;
    //             }
    //         }
    //     }
    //     if(no_valid_entries_found)
    //     {
    //         free_block(blk_offset);
    //         dir->mtim = time(NULL);
    //         dir->ctim = time(NULL);
    //     }
    // }
    return rv;

}

int get_freecount(uint32_t* bitmap, size_t num_entries){
    int len = num_entries/32;
    int off = num_entries%32;
    int free_entries = 0;
    int inner_loop = 32;

    for(int i=0; i<len; i++){
        uint32_t bm_region = bitmap[i];
        if(bm_region == 0xFFFFFFFF){
            continue;
        }

        if(i == len-1)  inner_loop = off;
        for(int k=0; k<inner_loop; k++){
            if((bm_region>>k & 0x1) == 0){
                free_entries++;
            }
        }
    }

    return free_entries;
}

/* --------------------------- FUSE Operations ------------------------------ */
int wfs_getattr(const char *path, struct stat *st)
{
    /* TODO */
    //return -ENOSYS;
    printf("Called getattr \n");
    struct wfs_inode* inode;
    char* copy = strdup(path);
    int rv = get_inode_from_path(copy, &inode);
    free(copy);
    if(rv == 0)
    {
        st->st_gid = inode->gid;
        st->st_uid = inode->uid;
        st->st_mode = inode->mode;
        st->st_nlink = inode->nlinks;
        st->st_size = inode->size;
        if (inode->mode & S_IFDIR)
            st->st_mode |= S_IFDIR;
        else
            st->st_mode |= S_IFREG;
        printf("Get attribute returned 0 \n");
        st->st_atime = inode->atim;
        st->st_ctime = inode->ctim;
        st->st_mtime = inode->mtim;
        return 0;
    }
    printf("Get attribute returned someting else \n");
    return rv;

}
int wfs_mknod(const char *path, mode_t mode, dev_t dev)
{
    printf("Entering mknod");
    //(void)dev; /* TODO */
    //return -ENOSYS;
    int len = strlen(path);
    char* file_name = strrchr(path, '/');
    int len1 = strlen(file_name);
    file_name = strtok(file_name, "/");
    printf("File name: %s",file_name);

    size_t parent_len = len - len1;
    char* parent_path_name = malloc(parent_len + 1);
    strncpy(parent_path_name, path, parent_len);
    parent_path_name[parent_len] = '\0';
    printf("Parent path: %s",parent_path_name);

    struct wfs_inode* parent_inode;
    int rv = get_inode_from_path(parent_path_name, &parent_inode);
    printf("Got the parent inode");

    if(rv == 0)
    {
        struct wfs_inode* file_inode = allocate_inode();
        printf("Returned from allocate inode \n");
        if(file_inode == NULL)
        {
            return -ENOSPC;
        }
        else
        {
            fillin_inode(file_inode, mode);
            printf("Returned from fillin inode \n");
            int rv2 = add_dentry(parent_inode, file_inode->num, file_name);
            printf("Returned from add_dentry \n");
            return rv2;
        }
    }
    return rv;
}
int wfs_mkdir(const char *path, mode_t mode)
{ 
    /* TODO */
    printf("Entering mkdir \n");
    //(void)dev; /* TODO */
    //return -ENOSYS;
    int len = strlen(path);

    char* dir_name = strrchr(path, '/');
    int len1 = strlen(dir_name);
    dir_name = strtok(dir_name, "/");
    //printf("Dir name: %s \n",dir_name);

    size_t parent_len = len - len1;
    char* parent_path_name = malloc(parent_len + 1);
    strncpy(parent_path_name, path, parent_len);
    parent_path_name[parent_len] = '\0';
    //printf("Parent path: %s \n",parent_path_name);

    struct wfs_inode* parent_inode;
    int rv = get_inode_from_path(parent_path_name, &parent_inode);
    //printf("Got the parent inode \n");

    char* parent_name = strrchr(parent_path_name, '/');
    parent_name = strtok(parent_name, "/");

    if(rv == 0)
    {
        struct wfs_inode* dir_inode = allocate_inode();
        //printf("Assigned inode number for dir: %d\n", dir_inode->num);
        //printf("Returned from allocate inode \n");
        if(dir_inode == NULL)
        {
            return ENOSPC;
        }
        else
        {
            mode = S_IFDIR | (mode & 0777);
            fillin_inode(dir_inode, mode );
            int rv2 = add_dentry(parent_inode, dir_inode->num, dir_name);
            //int rv3 = add_dentry(dir_inode, dir_inode->num, ".");
            //printf("Reached here \n");
            //int rv4 = add_dentry(dir_inode, parent_inode->num, "..");
            if(rv2 <0)
                return rv2;
        }
    }
    return rv;

    //return -ENOSYS;
}

int wfs_read(const char *path, char *buf, size_t len, off_t off, struct fuse_file_info *fi)
{
//TODO: Add error handling where file gets full 


    //(void)fi; /* TODO */
    //return -ENOSYS;

    struct wfs_inode* file;
    char* copy = strdup(path);
    //printf("Path : %s\n", copy);
    int rv = get_inode_from_path(copy, &file);

    //printf(" rv: %d\n", rv);
    //printf("File size: %ld\n", file->size);
    //printf("Length: %ld \n", len);
    len = MIN(len, file->size);


    //start of read that does not start at block boundary
    off_t start_offset = off;
    size_t start_len = MIN(len, BLOCK_SIZE - off % BLOCK_SIZE);

    printf("len:%ld\n", len);
    printf("start_len:%ld\n", start_len);

    //contiguous blocks write
    size_t con_len = ((len - start_len)/BLOCK_SIZE)*BLOCK_SIZE;
    int num_con_blocks = con_len / BLOCK_SIZE;

    //remaining len 
    size_t rem_len = len - start_len - con_len;

    if(rv == 0)
    {
        //printf("Entering read if condition \n");
        
        if(start_len)
        {
            char* start_d_off = data_offset(file, start_offset, 0);
            printf("first offset: %p\n", start_d_off);
            memcpy(buf, start_d_off, start_len);
        }

        if(con_len)
        {
            for(int i = 0; i < num_con_blocks; i++)
            {
                char* d_off = data_offset(file, start_offset + start_len + i*BLOCK_SIZE, 0);
                printf("block size offset: %p\n", d_off);
                memcpy(buf + start_len + i*BLOCK_SIZE ,d_off, BLOCK_SIZE);
            }
        }

        if(rem_len)
        {
            char*d_off = data_offset(file, start_offset + start_len + num_con_blocks * BLOCK_SIZE, 0);
            printf("last offset: %p\n", d_off);
            memcpy(buf + start_len + num_con_blocks * BLOCK_SIZE,d_off,rem_len);
        }
        //printf("%s\n", buf);
        file->atim = time(NULL);
        return len;
    }
    
    return rv;
}

int wfs_write(const char *path, const char *buf, size_t len, off_t off, struct fuse_file_info *fi)
{
    //TODO: Add error handling where file gets full 


    //(void)fi; /* TODO */
    //return -ENOSYS;

    struct wfs_inode* file;
    char* copy = strdup(path);
    int rv = get_inode_from_path(copy, &file);

    //printf("Entering write\n");
    //printf("Length: %ld \n", len);
    

    //start of read that does not start at block boundary
    printf("Offset in wfs_write: %ld\n", off);
    off_t start_offset = off;
    size_t start_len = MIN(len, BLOCK_SIZE - off % BLOCK_SIZE);

    //contiguous blocks write
    size_t con_len = ((len - start_len)/BLOCK_SIZE)*BLOCK_SIZE;
    int num_con_blocks = con_len / BLOCK_SIZE;

    //remaining len 
    size_t rem_len = len - start_len - con_len;

    if(rv == 0)
    {
        
        if(start_len)
        {
            //printf("Entering write if condition 1 \n");
            char* start_d_off = data_offset(file, start_offset, 1);
            if(start_d_off == NULL)
            {
                return -ENOSPC;
            }
            printf("offset: %p\n", start_d_off);
            memcpy(start_d_off, buf, start_len);
            //printf("%s\n", buf);
            //printf("in mem: %s\n", start_d_off);
        }

        if(con_len)
        {
            //printf("Entering write if condition 2 \n");
            for(int i = 0; i < num_con_blocks; i++)
            {
                char* d_off = data_offset(file, start_offset + start_len + i*BLOCK_SIZE, 1);
                if(d_off == NULL)
                {
                    return -ENOSPC;
                }
                printf("block size offset: %p\n", d_off);
                memcpy(d_off, buf + start_len + i*BLOCK_SIZE , BLOCK_SIZE);
            }
        }

        if(rem_len)
        {
            //printf("Entering write if condition 3 \n");
            char*d_off = data_offset(file, start_offset + start_len + num_con_blocks * BLOCK_SIZE, 1);
            if(d_off == NULL)
            {
                return -ENOSPC;
            }
            printf("last offset: %p\n", d_off);
            memcpy(d_off, buf + start_len + num_con_blocks * BLOCK_SIZE, rem_len);
        }
        
        // Update file size correctly
        off_t end_offset = off + len;
        if (file->size < end_offset) {
            file->size = end_offset;
        }
        file->ctim = time(NULL);
        return len;
    }
    
    return rv;
}

int wfs_readdir(const char *path, void *buf, fuse_fill_dir_t filler, off_t off, struct fuse_file_info *fi)
{
    //(void)off;
    //(void)fi; /* TODO */
    //return -ENOSYS;
    //printf("Read dir called \n");
    struct wfs_inode* dir;
    char* copy = strdup(path);
    int rv = get_inode_from_path(copy, &dir);

    struct wfs_sb* sb = (struct wfs_sb*)mregion;
    uint32_t* data_bitmap = (uint32_t*)((char*)mregion + sb->d_bitmap_ptr);
    
    if(rv == 0)
    {
        for(int i = 0; i < N_BLOCKS; i++){
            off_t block_offset = dir->blocks[i];
            if(block_offset != 0 && check_bitmap(block_offset, data_bitmap)){
                printf("block number from readdir: %d\n", i);
                printf("block offset: %ld\n", block_offset);
                struct wfs_dentry * dentries = (struct wfs_dentry *)((char*)mregion + block_offset);
                for(int j = 0; j < 16; j++)
                {
                    struct wfs_dentry entry = dentries[j];
                    if(entry.num != 0)
                    {
                        pid_t pid = fuse_get_context()->pid;
                        char path[30];
                        char command[30];
                        snprintf(path, 30, "/proc/%d/comm", pid);
                        FILE *fp = fopen(path, "r");
                        if(fp)
                        {
                            printf("Found the file for pid: %d\n",pid);
                            if(fgets(command, 30, fp) != NULL)
                            {
                                printf("Read the line: %s",command);
                                if(strcmp(command, "ls\n") == 0)
                                {
                                    char out[50];
                                    add_ansi_codes(entry.name, out, entry.num , 50);
                                    filler(buf, out , NULL, 0);
                                }
                                else
                                {
                                    printf("Entered the else condition\n");
                                    filler(buf, entry.name, NULL, 0);
                                }
                            }
                        }
                    }
                }
            }
        }
        dir->atim = time(NULL);
    }

    return rv;

}
int wfs_unlink(const char *path)
{ 
    //printf("Unlink called \n");
    /* TODO */
    struct wfs_inode* inode_to_del;
    char* copy = strdup(path);
    int rv = get_inode_from_path(copy, &inode_to_del);

    struct wfs_sb* sb = (struct wfs_sb*)(mregion);
    uint32_t* data_bitmap = (uint32_t*)((char*)mregion + sb->d_bitmap_ptr);

    if(rv == 0)
    {
        int inum = inode_to_del->num;

        //get parent path name -> use it to get parent inode
        int len = strlen(path);
        char* file_name = strrchr(path, '/');
        int len1 = strlen(file_name);

        size_t parent_len = len - len1;
        char* parent_path_name = malloc(parent_len + 1);
        strncpy(parent_path_name, path, parent_len);
        parent_path_name[parent_len] = '\0';

        struct wfs_inode* parent_inode; 
        get_inode_from_path(parent_path_name, &parent_inode);


        remove_dentry(parent_inode, inum);

        off_t block_offset;
        for(int i = 0; i <= D_BLOCK; i++)
        {
            block_offset = inode_to_del->blocks[i];
            if(block_offset != 0 && check_bitmap(block_offset, data_bitmap))
            {
                free_block(block_offset);
            }
        }

        block_offset = inode_to_del->blocks[IND_BLOCK];
        if(block_offset != 0 && check_bitmap(block_offset, data_bitmap))
        {
            off_t* dir_block_offsets = (off_t*)((char*)mregion + sb->d_blocks_ptr + block_offset);
            for(int i = 0; i < BLOCK_SIZE/sizeof(uint32_t); i++)
            {
                if(dir_block_offsets[i] != 0 && check_bitmap(dir_block_offsets[i], data_bitmap))
                {
                    free_block(dir_block_offsets[i]);
                }
            }
        }

        free_inode(inode_to_del);
        inode_to_del->ctim = time(NULL);

    }

    return rv;
    //return -ENOSYS;
}
int wfs_rmdir(const char *path)
{ 
    printf("Rm Directory called \n");
    /* TODO */
    struct wfs_sb* sb = (struct wfs_sb*)(mregion);
    uint32_t* data_bitmap = (uint32_t*)((char*)mregion + sb->d_bitmap_ptr);

    struct wfs_inode* inode_to_del;
    char* copy = strdup(path);
    int rv = get_inode_from_path(copy, &inode_to_del);

    if(rv == 0)
    {
        int inum = inode_to_del->num;

        //get parent path name -> use it to get parent inode
        int len = strlen(path);
        char* file_name = strrchr(path, '/');
        int len1 = strlen(file_name);

        size_t parent_len = len - len1;
        char* parent_path_name = malloc(parent_len + 1);
        strncpy(parent_path_name, path, parent_len);
        parent_path_name[parent_len] = '\0';

        struct wfs_inode* parent_inode; 
        get_inode_from_path(parent_path_name, &parent_inode);


        remove_dentry(parent_inode, inum);

        
        off_t block_offset;
        for(int i = 0; i <= D_BLOCK; i++)
        {
            block_offset = inode_to_del->blocks[i];
            if(block_offset != 0 && check_bitmap(block_offset, data_bitmap))
            {
                free_block(block_offset);
            }
        }

        free_inode(inode_to_del);
        inode_to_del->ctim = time(NULL);

    }
    return rv;
    //return -ENOSYS;
}

/* TODO PART 2: statfs implementation */
int wfs_statfs(const char *path, struct statvfs *st)
{
    //printf("Statfs called \n");
    // (void)path; /* TODO */

    struct wfs_inode* inode;
    char* copy = strdup(path);
    int rv = get_inode_from_path(copy, &inode);

    struct wfs_sb* sb   = (struct wfs_sb*)(mregion);
    uint32_t* i_bitmap  = (uint32_t*)((char*)mregion + sb->i_bitmap_ptr);
    uint32_t* d_bitmap  = (uint32_t*)((char*)mregion + sb->d_bitmap_ptr);

    printf("Inode bitmap \n");
    for(int i = 0; i < sb->num_inodes/32; i++)
    {
        for (int j = 31; j >= 0; j--) {
        printf("%d", (i_bitmap[i] >> j) & 1);
        if (j % 8 == 0 && j != 0) printf(" "); // group bytes
    }
    }
    printf("dbitmap:\n");
    for(int i = 0; i < sb->num_data_blocks/32; i++)
    {
        for (int j = 31; j >= 0; j--) {
        printf("%d", (d_bitmap[i] >> j) & 1);
        if (j % 8 == 0 && j != 0) printf(" "); // group bytes
    }
    }
    //printf("dblocks: %ld\n", sb->d_blocks_ptr);
    //printf("iblocks: %ld\n", sb->i_blocks_ptr);
    printf("number of data blocks: %ld\n", sb->num_data_blocks);
    printf("inodes: %ld\n", sb->num_inodes);

    if(rv == 0){
        st->f_bsize      = 512;
        st->f_frsize     = 512;
        st->f_blocks     = sb->num_data_blocks;
        st->f_bfree      = get_freecount(d_bitmap, sb->num_data_blocks);
        st->f_bavail     = st->f_bfree;
        st->f_files      = sb->num_inodes;
        st->f_ffree      = get_freecount(i_bitmap, sb->num_inodes);
        st->f_favail     = st->f_ffree;
        // st->f_fsid      = 0;
        // st->f_flag      = 0;
        // st->f_namemax   = 0;
        // st->__f_spare   = 0;
    }

    return rv;
}

/* TODO PART 3: ensure time updates in read/write/readdir/add/remove operations
Atime: successful read of file data or directory list;
Mtime/Ctime: upon content/metadata change */

/* TODO PART 4: xattr user.color + colored names when process name == "ls" */
int wfs_setxattr(const char *path, const char *name, const char *value, size_t size, int flags)
{
    // (void)path;
    // (void)name;
    // (void)value;
    // (void)size;
    // (void)flags;
    // return -ENOSYS;

    printf("Inside setxattr\n");
    struct wfs_inode* file;
    char* copy = strdup(path);
    int rv = get_inode_from_path(copy, &file);

    if(rv == 0)
    {
        uint8_t color_code; 
        parse_color_name(value, &color_code);
        file->color = (wfs_color_t)color_code;
        printf("color code: %u\n", color_code);
        file->ctim = time(NULL);
    }

    return rv;
}
int wfs_getxattr(const char *path, const char *name, char *value, size_t size)
{
    // (void)path;
    // (void)name;
    // (void)value;
    // (void)size;
    // return -ENOSYS;

    struct wfs_inode* file;
    char* copy = strdup(path);
    int rv = get_inode_from_path(copy, &file);

    if(rv == 0)
    {
        wfs_color_t color_code = file->color;
        const wfs_color_info *info = wfs_color_from_code(color_code);
        printf("Name of color:%s \n", info->name);
        size_t needed = strlen(info->name);
        if(size == 0)
        {
            return needed;
        }
        if(size < needed)
        {
            return -ERANGE;
        }
        strcpy(value, info->name);

        return needed;

        printf("Value:%s \n", value);
    }

    return rv;
}
int wfs_removexattr(const char *path, const char *name)
{
    // (void)path;
    // (void)name;
    // return -ENOSYS;

    struct wfs_inode* file;
    char* copy = strdup(path);
    int rv = get_inode_from_path(copy, &file);

    if(rv == 0)
    {
        file->color = WFS_COLOR_NONE;
        file->ctim = time(NULL);
    }

    return rv;

}

static struct fuse_operations wfs_ops = {
    .getattr = wfs_getattr,
    .mknod = wfs_mknod,
    .mkdir = wfs_mkdir,
    .read = wfs_read,
    .write = wfs_write,
    .readdir = wfs_readdir,
    .unlink = wfs_unlink,
    .rmdir = wfs_rmdir,
    .statfs = wfs_statfs,
    .setxattr = wfs_setxattr,
    .getxattr = wfs_getxattr,
    .removexattr = wfs_removexattr,
};

/* ------------------------------ Mount Entry ------------------------------- */
int main(int argc, char *argv[])
{
    int fuse_stat;
    struct stat sb;
    int fd;
    char* diskimage = strdup(argv[1]);

    // shift args down by one for fuse
    for (int i = 2; i < argc; i++) {
        argv[i-1] = argv[i];
    }
    argc -= 1;

    // open the file
    if ((fd = open(diskimage, O_RDWR, 0666)) < 0) {
        perror("open failed main\n");
        return 1;
    }

    // stat so we know how large the mmap needs to be
    if (fstat(fd, &sb) < 0) {
        perror("stat");
        return 1;
    }

    // setup mmap
    mregion = mmap(NULL, sb.st_size, PROT_READ | PROT_WRITE, MAP_SHARED, fd, 0);
    if (mregion == NULL) {
        //printf("error mmaping file\n");
        return 1;
    }

    assert(retrieve_inode(0) != NULL);
    //struct wfs_inode* root = retrieve_inode(0);

    //add_dentry(root, 0, ".");
    fuse_stat = fuse_main(argc, argv, &wfs_ops, NULL);

    munmap(mregion, sb.st_size);
    close(fd);
    return fuse_stat;
}