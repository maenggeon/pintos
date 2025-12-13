#include "threads/palloc.h"
#include <bitmap.h>
#include <debug.h>
#include <inttypes.h>
#include <round.h>
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include "threads/loader.h"
#include "threads/synch.h"
#include "threads/vaddr.h"

/* Page allocator.  Hands out memory in page-size (or
   page-multiple) chunks.  See malloc.h for an allocator that
   hands out smaller chunks.

   System memory is divided into two "pools" called the kernel
   and user pools.  The user pool is for user (virtual) memory
   pages, the kernel pool for everything else.  The idea here is
   that the kernel needs to have memory for its own operations
   even if user processes are swapping like mad.

   By default, half of system RAM is given to the kernel pool and
   half to the user pool.  That should be huge overkill for the
   kernel pool, but that's just fine for demonstration purposes. */

/* A memory pool. */
struct pool {
    struct lock lock;        /* Mutual exclusion. */
    struct bitmap *used_map; /* Bitmap of free pages. */
    uint8_t *base;           /* Base of pool. */
    size_t next_fit_idx;     /* 다음 검색 시작 위치 */  
};

/* Two pools: one for kernel data, one for user pages. */
static struct pool kernel_pool, user_pool;

/* 버디 시스템 */
static struct list kernel_buddy[MAX_ORDER + 1];
static uint8_t *page_status;  // 상위 4비트: order, 하위 4비트: 플래그
#define PAGE_FREE 0x01
#define PAGE_ALLOCATED 0x00
#define GET_ORDER(status) ((status) >> 4)
#define GET_FLAG(status) ((status) & 0x0F)
#define MAKE_STATUS(order, flag) (((order) << 4) | (flag))


static void init_pool(struct pool *, void *base, size_t page_cnt,
                      const char *name);
static bool page_from_pool(const struct pool *, void *page);

/* Current allocation mode. */
static enum palloc_mode palloc_mode = PAL_FIRST_FIT;

/* 과제 구현 */
size_t palloc_next_fit(struct pool *pool, size_t page_cnt);
size_t palloc_bext_fit(struct pool *pool, size_t page_cnt);
size_t palloc_buddy(struct pool *pool, size_t page_cnt);

/* 버디 */
static void init_buddy (void);
static bool buddy_split(size_t target_order);
static void buddy_merge(struct buddy_block *b, size_t order);
static void buddy_free(void *page, size_t order);
static void* buddy_alloc(size_t order);



/* Sets the allocation mode. */
void
palloc_set_mode (enum palloc_mode mode)
{
  palloc_mode = mode;
}

/* Initializes the page allocator.  At most USER_PAGE_LIMIT
   pages are put into the user pool. */
void palloc_init(size_t user_page_limit)
{
    /* Free memory starts at 1 MB and runs to the end of RAM. */
    uint8_t *free_start = ptov(1024 * 1024);
    uint8_t *free_end = ptov(init_ram_pages * PGSIZE);
    size_t free_pages = (free_end - free_start) / PGSIZE;
    size_t user_pages = free_pages / 2;
    size_t kernel_pages;
    if (user_pages > user_page_limit)
        user_pages = user_page_limit;
    kernel_pages = free_pages - user_pages;

    /* Give half of memory to kernel, half to user. */
    init_pool(&kernel_pool, free_start, kernel_pages, "kernel pool");
    init_pool(&user_pool, free_start + kernel_pages * PGSIZE,
              user_pages, "user pool");
    init_buddy();
}

/* Obtains and returns a group of PAGE_CNT contiguous free pages.
   If PAL_USER is set, the pages are obtained from the user pool,
   otherwise from the kernel pool.  If PAL_ZERO is set in FLAGS,
   then the pages are filled with zeros.  If too few pages are
   available, returns a null pointer, unless PAL_ASSERT is set in
   FLAGS, in which case the kernel panics. */
void *
palloc_get_multiple(enum palloc_flags flags, size_t page_cnt)
{
    struct pool *pool = flags & PAL_USER ? &user_pool : &kernel_pool;
    void *pages;
    size_t page_idx;

    if (page_cnt == 0)
        return NULL;

    lock_acquire(&pool->lock);
    switch (palloc_mode)
    {
    case PAL_FIRST_FIT:
        page_idx = bitmap_scan_and_flip(pool->used_map, 0, page_cnt, false);
        break;
    case PAL_NEXT_FIT:
        page_idx = palloc_next_fit(pool, page_cnt);
        break;
    case PAL_BEST_FIT:
        page_idx = palloc_bext_fit(pool, page_cnt);
        break;
    case PAL_BUDDY:
        // TODO: 구현
        page_idx = palloc_buddy(pool, page_cnt);        
        break;
    }
    lock_release(&pool->lock);

    if (page_idx != BITMAP_ERROR)
        pages = pool->base + PGSIZE * page_idx;
    else
        pages = NULL;

    if (pages != NULL) {
        if (flags & PAL_ZERO)
            memset(pages, 0, PGSIZE * page_cnt);
    } else {
        if (flags & PAL_ASSERT)
            PANIC("palloc_get: out of pages");
    }

    return pages;
}

/* Obtains a single free page and returns its kernel virtual
   address.
   If PAL_USER is set, the page is obtained from the user pool,
   otherwise from the kernel pool.  If PAL_ZERO is set in FLAGS,
   then the page is filled with zeros.  If no pages are
   available, returns a null pointer, unless PAL_ASSERT is set in
   FLAGS, in which case the kernel panics. */
void *
palloc_get_page(enum palloc_flags flags)
{
    return palloc_get_multiple(flags, 1);
}

/* Frees the PAGE_CNT pages starting at PAGES. */
void palloc_free_multiple(void *pages, size_t page_cnt)
{
    struct pool *pool;
    size_t page_idx;

    ASSERT(pg_ofs(pages) == 0);
    if (pages == NULL || page_cnt == 0)
        return;

    if (page_from_pool(&kernel_pool, pages))
        pool = &kernel_pool;
    else if (page_from_pool(&user_pool, pages))
        pool = &user_pool;
    else
        NOT_REACHED();

    page_idx = pg_no(pages) - pg_no(pool->base);

#ifndef NDEBUG
    memset(pages, 0xcc, PGSIZE * page_cnt);
#endif

    ASSERT(bitmap_all(pool->used_map, page_idx, page_cnt));
    bitmap_set_multiple(pool->used_map, page_idx, page_cnt, false);

    if (palloc_mode == PAL_BUDDY) {
        size_t order = 0;
        size_t required_pages = 1;
        while (required_pages < page_cnt) {
            required_pages <<= 1;
            order++;
        }
        
        if (order > MAX_ORDER) {
            PANIC("Invalid page count for buddy free");
        }
        buddy_free(pages, order);
    }
}

/* Frees the page at PAGE. */
void palloc_free_page(void *page)
{
    palloc_free_multiple(page, 1);
}

/* Returns the index of the page in the pool's bitmap. */
size_t
palloc_get_page_index (void *page)
{
  struct pool *pool;

  if (page_from_pool (&kernel_pool, page))
    pool = &kernel_pool;
  else if (page_from_pool (&user_pool, page))
    pool = &user_pool;
  else
    return BITMAP_ERROR;

  return pg_no (page) - pg_no (pool->base);
}

/* Initializes pool P as starting at START and ending at END,
   naming it NAME for debugging purposes. */
static void
init_pool(struct pool *p, void *base, size_t page_cnt, const char *name)
{
    /* We'll put the pool's used_map at its base.
     Calculate the space needed for the bitmap
     and subtract it from the pool's size. */
    size_t bm_pages = DIV_ROUND_UP(bitmap_buf_size(page_cnt), PGSIZE);
    if (bm_pages > page_cnt)
        PANIC("Not enough memory in %s for bitmap.", name);
    page_cnt -= bm_pages;

    printf("%zu pages available in %s.\n", page_cnt, name);

    /* Initialize the pool. */
    lock_init(&p->lock);
    p->used_map = bitmap_create_in_buf(page_cnt, base, bm_pages * PGSIZE);
    p->base = base + bm_pages * PGSIZE;
    p->next_fit_idx = 0;
}

/* Returns true if PAGE was allocated from POOL,
   false otherwise. */
static bool
page_from_pool(const struct pool *pool, void *page)
{
    size_t page_no = pg_no(page);
    size_t start_page = pg_no(pool->base);
    size_t end_page = start_page + bitmap_size(pool->used_map);

    return page_no >= start_page && page_no < end_page;
}


/* Next Fit 구현 */
size_t palloc_next_fit(struct pool *pool, size_t page_cnt)
{
    size_t page_idx;
    page_idx = bitmap_scan_and_flip(pool->used_map, pool->next_fit_idx, page_cnt, false);
    
    if (page_idx == BITMAP_ERROR) {
        page_idx = bitmap_scan_and_flip(pool->used_map, 0, page_cnt, false);
    }

    if (page_idx != BITMAP_ERROR) {
        pool->next_fit_idx = page_idx + page_cnt;
        if (pool->next_fit_idx >= bitmap_size(pool->used_map)) {
            pool->next_fit_idx = 0;
        }
    }
    return page_idx;
}

/* Best Fit 구현 */
size_t palloc_bext_fit(struct pool *pool, size_t page_cnt)
{
    size_t page_idx = BITMAP_ERROR;
    size_t min_size = (size_t)-1;
    size_t total_pages = bitmap_size(pool->used_map);
    
    size_t i = 0;
    while (i < total_pages) {
        if (!bitmap_test(pool->used_map, i)) {
            // 연속된 빈 페이지 개수 계산
            size_t hole_start = i;
            size_t hole_size = 0;
            
            while (i < total_pages && !bitmap_test(pool->used_map, i)) {
                hole_size++;
                i++;
            }
            
            // 요청한 크기 이상이고, 현재 best보다 작으면 갱신
            if (hole_size >= page_cnt && hole_size < min_size) {
                page_idx = hole_start;
                min_size = hole_size;
                
                // 정확히 맞는 크기를 찾으면 즉시 반환
                if (hole_size == page_cnt) {
                    break;
                }
            }

        } else {
            i++;
        }
    }
    
    // best fit을 찾았으면 비트맵에 표시
    if (page_idx != BITMAP_ERROR) {
        bitmap_set_multiple(pool->used_map, page_idx, page_cnt, true);
    }
    
    return page_idx;
}

#include "tests/threads/tests.h"

/* Buddy 구현 */
size_t palloc_buddy(struct pool *pool, size_t page_cnt)
{
    size_t order = 0;
    size_t required_pages = 1;
    while (required_pages < page_cnt) {
        required_pages <<= 1;
        order++;
    }
    
    if (order > MAX_ORDER) { 
        return BITMAP_ERROR;
    }

    /* buddy_alloc 사용 */
    void *pages = buddy_alloc(order);
    if (pages == NULL) {
        return BITMAP_ERROR;
    }
    
    /* 페이지 인덱스 계산 */
    size_t page_idx = ((uint8_t *)pages - pool->base) / PGSIZE;
    
    /* 비트맵에 할당 표시 */
    bitmap_set_multiple(pool->used_map, page_idx, required_pages, true);
    
    return page_idx;
}

/* 초기화 */
static void
init_buddy (void)
{
    struct pool *pool = &kernel_pool;
    size_t total_pages = bitmap_size(pool->used_map);
    
    /* 페이지 상태 배열 할당 */
    page_status = malloc(total_pages * sizeof(uint8_t));
    if (page_status == NULL) {
        PANIC("Cannot allocate page_status array");
    }
    memset(page_status, PAGE_ALLOCATED, total_pages);
    
    /* 리스트 초기화 */
    for (size_t i = 0; i <= MAX_ORDER; i++) {
        list_init(&kernel_buddy[i]);
    }
   
    size_t curr_page_idx = 0;
    
    while (curr_page_idx < total_pages) {
        /* 현재 위치에서 만들 수 있는 가장 큰 정렬된 블록 찾기 */
        int order = MAX_ORDER;
        size_t order_pages;
        
        while (order >= 0) {
            order_pages = (1 << order);
            /* 정렬 조건과 크기 조건 모두 만족 */
            if ((curr_page_idx & (order_pages - 1)) == 0 && 
                curr_page_idx + order_pages <= total_pages) {
                break;
            }
            order--;
        }
        
        if (order < 0) break;
        
        /* 페이지 헤더에 메타데이터 생성 */
        uint8_t *page_addr = pool->base + curr_page_idx * PGSIZE;
        struct buddy_block *block = (struct buddy_block *)page_addr;
        
        block->page_idx = curr_page_idx;
        page_status[curr_page_idx] = MAKE_STATUS(order, PAGE_FREE);
        
        list_push_back(&kernel_buddy[order], &block->elem);
        
        curr_page_idx += order_pages;
    }
}
/* 블록 분할 - 재귀 제거 및 최적화 */
static bool 
buddy_split(size_t target_order)
{
    if (target_order >= MAX_ORDER || target_order == 0) {
        return false;
    }

    /* 상위 order부터 사용 가능한 블록 찾기 */
    size_t order = target_order + 1;
    while (order <= MAX_ORDER && list_empty(&kernel_buddy[order])) {
        order++;
    }
    
    if (order > MAX_ORDER) {
        return false;  /* 사용 가능한 블록 없음 */
    }

    /* order부터 target_order까지 순차적으로 분할 */
    while (order > target_order) {
        struct list_elem *e = list_pop_front(&kernel_buddy[order]);
        if (e == NULL) {
            return false;
        }

        struct buddy_block *block = list_entry(e, struct buddy_block, elem);
        size_t page_idx = block->page_idx;
        
        order--;  /* 한 단계 작은 블록으로 분할 */
        size_t half_size = 1 << order;
        
        /* 왼쪽 블록: 기존 위치 재사용 */
        struct buddy_block *left_block = block;
        left_block->page_idx = page_idx;
        page_status[page_idx] = MAKE_STATUS(order, PAGE_FREE);
        list_push_back(&kernel_buddy[order], &left_block->elem);
        
        /* 오른쪽 블록: 새 위치에 생성 */
        size_t right_page_idx = page_idx + half_size;
        uint8_t *right_addr = kernel_pool.base + right_page_idx * PGSIZE;
        struct buddy_block *right_block = (struct buddy_block *)right_addr;
        right_block->page_idx = right_page_idx;
        page_status[right_page_idx] = MAKE_STATUS(order, PAGE_FREE);
        list_push_back(&kernel_buddy[order], &right_block->elem);
    }
    
    return true;
}

/* 블록 병합 - 해시 테이블 대신 page_status 활용 */
static void 
buddy_merge(struct buddy_block *b, size_t order)
{
    size_t current_page_idx = b->page_idx;
    
    while (order < MAX_ORDER) {
        size_t block_size = 1 << order;
        
        /* 버디 페이지 인덱스 계산 (XOR 연산) */
        size_t buddy_page_idx = current_page_idx ^ block_size;
        
        /* 범위 체크 */
        size_t total_pages = bitmap_size(kernel_pool.used_map);
        if (buddy_page_idx >= total_pages) {
            break;
        }
        
        /* page_status로 빠른 체크 */
        uint8_t buddy_status = page_status[buddy_page_idx];
        if (GET_FLAG(buddy_status) != PAGE_FREE || GET_ORDER(buddy_status) != order) {
            /* 버디가 free가 아니거나 다른 order면 병합 불가 */
            break;
        }
        
        /* 리스트에서 버디 제거 */
        uint8_t *buddy_addr = kernel_pool.base + buddy_page_idx * PGSIZE;
        struct buddy_block *buddy_block = (struct buddy_block *)buddy_addr;
        list_remove(&buddy_block->elem);
        
        /* 병합: 낮은 인덱스가 새 블록의 시작 */
        size_t merged_page_idx = current_page_idx & ~block_size;  /* 비트 연산으로 최적화 */
        
        current_page_idx = merged_page_idx;
        order++;
        
        /* 상태 업데이트 */
        page_status[merged_page_idx] = MAKE_STATUS(order, PAGE_FREE);
    }
    
    /* 최종 블록을 free list에 추가 */
    uint8_t *final_addr = kernel_pool.base + current_page_idx * PGSIZE;
    struct buddy_block *final_block = (struct buddy_block *)final_addr;
    final_block->page_idx = current_page_idx;
    page_status[current_page_idx] = MAKE_STATUS(order, PAGE_FREE);
    
    list_push_back(&kernel_buddy[order], &final_block->elem);
}

static void *
buddy_alloc(size_t order)
{
    if (order > MAX_ORDER) {
        return NULL;
    }
    
    /* 해당 order에 블록이 없으면 분할 */
    if (list_empty(&kernel_buddy[order])) {
        if (!buddy_split(order)) {
            return NULL;  /* 메모리 부족 */
        }
    }
    
    /* 블록 할당 */
    struct list_elem *e = list_pop_front(&kernel_buddy[order]);
    if (e == NULL) {
        return NULL;
    }
    
    struct buddy_block *block = list_entry(e, struct buddy_block, elem);
    size_t page_idx = block->page_idx;
    
    /* 상태 업데이트 */
    page_status[page_idx] = MAKE_STATUS(order, PAGE_ALLOCATED);
    
    return kernel_pool.base + page_idx * PGSIZE;
}

/* 블록 해제 */
static void
buddy_free(void *page, size_t order)
{
    if (page == NULL || order > MAX_ORDER) {
        return;
    }
    
    size_t page_idx = ((uint8_t *)page - kernel_pool.base) / PGSIZE;
    
    /* 상태 확인 */
    if (GET_FLAG(page_status[page_idx]) == PAGE_FREE) {
        PANIC("Double free detected");
    }
    
    /* 페이지 헤더에 메타데이터 재생성 */
    struct buddy_block *block = (struct buddy_block *)page;
    block->page_idx = page_idx;
    
    /* 병합 시도 */
    buddy_merge(block, order);
}