#include "tests/threads/tests.h"
#include "threads/palloc.h"
#include <stdio.h>

static void *ptrs[10];

void test_buddy (void) 
{
  palloc_set_mode (PAL_BUDDY);
  msg("Buddy System test\n");
  msg("--- Phase 1: Initial Allocations (A, B, C, D) ---");
  ptrs[1] = palloc_get_multiple(PAL_ZERO, 64);
  ptrs[2] = palloc_get_multiple(PAL_ZERO, 32);
  ptrs[3] = palloc_get_multiple(PAL_ZERO, 4);
  ptrs[4] = palloc_get_multiple(PAL_ZERO, 2);
  ptrs[5] = palloc_get_multiple(PAL_ZERO, 1);

  msg("Allocated A (64 pages) at %p", ptrs[1]);
  msg("Allocated B (32 pages) at %p", ptrs[2]);
  msg("Allocated C (4 pages) at %p", ptrs[3]);
  msg("Allocated D (2 pages) at %p", ptrs[4]);
  msg("Allocated E (1 pages) at %p", ptrs[5]);
  msg("--- Phase 2: Free B and D to create holes ---");
  palloc_free_multiple(ptrs[1], 64); //Free B
  palloc_free_multiple(ptrs[3], 4); //Free D
  msg("Freed A (64 pages) at %p", ptrs[1]);
  msg("Freed C (4 pages) at %p", ptrs[3]);

  msg("--- Phase 3: Allocate G (10 pages) ---");
  ptrs[6] = palloc_get_multiple(PAL_ZERO, 16); 
  msg("Allocated G (10 pages) at %p", ptrs[6]);
  if(ptrs[6] == ptrs[1]){
    msg("SUCCESS");
  }
  else{
    msg("FAIL");
  }
}