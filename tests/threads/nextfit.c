#include "tests/threads/tests.h"
#include "threads/palloc.h"
#include <stdio.h>

static void *ptrs[10];

void test_nextfit (void) 
{
  palloc_set_mode (PAL_NEXT_FIT);
  msg("Next Fit test\n");
  msg("--- Phase 1: Initial Allocations (A, B, C) ---");

  ptrs[0] = palloc_get_multiple(PAL_ZERO, 4); //A
  ptrs[1] = palloc_get_multiple(PAL_ZERO, 2); //B
  ptrs[2] = palloc_get_multiple(PAL_ZERO, 4); //C

  msg("Allocated A (4 pages) at %p", ptrs[0]);
  msg("Allocated B (2 pages) at %p", ptrs[1]);
  msg("Allocated C (4 pages) at %p", ptrs[2]);

  msg("--- Phase 2: Free A to create a hole ---");
  msg("Freed A (4 pages) at %p", ptrs[0]);
  palloc_free_multiple(ptrs[0], 4); //Free A

  msg("--- Phase 3: Allocate D (4 pages) ---");
  ptrs[3] = palloc_get_multiple(PAL_ZERO, 4); //D

  msg("Allocated D (4 pages) at %p", ptrs[3]);
  if(ptrs[3] == ptrs[0]){
    msg("FAIL");
  }
  else{
    msg("SUCCESS");
  }
}