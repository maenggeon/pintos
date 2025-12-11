#include "tests/threads/tests.h"
#include "threads/palloc.h"
#include <stdio.h>

static void *ptrs[10];

void test_bestfit (void) 
{
  palloc_set_mode (PAL_BEST_FIT);
  
  msg("Best Fit test\n");
  msg("--- Phase 1: Initial Allocations (A, B, C, D, E) ---");
  ptrs[0] = palloc_get_multiple(PAL_ZERO, 1); //A
  ptrs[1] = palloc_get_multiple(PAL_ZERO, 4); //B
  ptrs[2] = palloc_get_multiple(PAL_ZERO, 3); //C
  ptrs[3] = palloc_get_multiple(PAL_ZERO, 2); //D
  ptrs[4] = palloc_get_multiple(PAL_ZERO, 2); //E

  msg("Allocated A (1 page) at %p", ptrs[0]);
  msg("Allocated B (4 pages) at %p", ptrs[1]);
  msg("Allocated C (3 pages) at %p", ptrs[2]);
  msg("Allocated D (2 pages) at %p", ptrs[3]);
  msg("Allocated E (2 pages) at %p", ptrs[4]);
  
  msg("--- Phase 2: freed B and D to create holes ---");
  palloc_free_multiple(ptrs[1], 4); //Free B
  palloc_free_multiple(ptrs[3], 2); //Free D

  msg("--- Phase 3: Allocate F (2 pages) ---");
  ptrs[5] = palloc_get_multiple(PAL_ZERO, 2); //allocate F in hole D

  msg("Allocated F (2 pages) at %p", ptrs[5]);
  if(ptrs[5] == ptrs[3]){
    msg("SUCCESS");
  }
  else{
    msg("FAIL");
  }
}