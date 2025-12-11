#include "tests/threads/tests.h"
#include "threads/palloc.h"
#include <stdio.h>

// 할당된 페이지 주소를 저장할 배열
static void *ptrs[10];

/*
 * First Fit 메모리 할당 전략을 테스트하는 함수입니다.
 * 1. A(4), B(2), C(4) 페이지를 순차적으로 할당합니다.
 * 2. A와 C를 해제하여 [ HOLE(4) | B(2) | HOLE(4) ] 구조를 만듭니다.
 * 3. 4 페이지 크기의 D를 요청했을 때, First Fit 전략에 따라
 * 가장 먼저 발견되는 A의 홀 공간에 할당되는지 검증합니다.
 */
void
test_firstfit (void) 
{
    // First Fit 전략을 명시적으로 설정합니다.
    palloc_set_mode (PAL_FIRST_FIT);
    
    msg("--- First Fit Test Start ---");

    // 1. Initial Allocations (A, B, C)
    msg("Phase 1: Initial Allocations (A:4, B:2, C:4 pages)");
    ptrs[0] = palloc_get_multiple(PAL_ZERO, 4); // A: 4 pages
    ptrs[1] = palloc_get_multiple(PAL_ZERO, 2); // B: 2 pages
    ptrs[2] = palloc_get_multiple(PAL_ZERO, 4); // C: 4 pages

    if (!ptrs[0] || !ptrs[1] || !ptrs[2]) {
        fail("Initial allocation failed.");
    }

    msg("A (4 pages) allocated at: %p", ptrs[0]);
    msg("B (2 pages) allocated at: %p", ptrs[1]);
    msg("C (4 pages) allocated at: %p", ptrs[2]);

    // 2. Creating Holes: [ HOLE(4) | B(2) | HOLE(4) | ... ]
    msg("Phase 2: Creating Holes by freeing A and C");
    palloc_free_multiple(ptrs[0], 4); // A 해제 (첫 번째 4 페이지 홀)
    palloc_free_multiple(ptrs[2], 4); // C 해제 (두 번째 4 페이지 홀)
    msg("A and C freed. Memory map: [ HOLE(A) | B | HOLE(C) ]");

    // 3. First Fit Check (Request D: 4 pages)
    // First Fit은 A의 위치(첫 번째 홀)에 할당해야 합니다.
    msg("Phase 3: First Fit Check (Request D: 4 pages)");
    ptrs[3] = palloc_get_multiple(PAL_ZERO, 4); // D: 4 pages

    if (!ptrs[3]) {
        fail("Allocation of D (4 pages) failed.");
    }
    
    msg("D (4 pages) allocated at: %p", ptrs[3]);

    // 검증: D의 주소가 해제된 A의 주소와 정확히 일치해야 First Fit이 맞습니다.
    if (ptrs[3] == ptrs[0]) {
        msg("SUCCESS: D was allocated to the first available hole (A's old location: %p).", ptrs[0]);
    } else {
        // 실패 시, 예상된 위치와 실제 할당된 위치를 모두 출력합니다.
        fail("FAILURE: D was not allocated to the first hole (Expected: %p, Actual: %p).", 
             ptrs[0], ptrs[3]);
    }

    // 4. Clean Up
    msg("Phase 4: Cleaning up remaining allocations (B and D)");
    palloc_free_multiple(ptrs[1], 2); // B 해제
    palloc_free_multiple(ptrs[3], 4); // D 해제

    msg("--- First Fit Test Complete ---");
}

/* * 테스트 파일에 메인 함수를 추가하고 위 함수를 실행 목록에 넣습니다. 
 * (Pintos 환경에 따라 이 부분은 main.c 또는 run_test 함수에 추가될 수도 있습니다.)
 *
 * 아래는 palloc_test.c에 맞춘 예시입니다.
 */

// #include "tests/lib.h"
// #include "threads/init.h"

// void 
// run_test (const char *name)
// {
//     if (!strcmp(name, "firstfit")) {
//         test_firstfit();
//     } else {
//         test_user_instruction();
//     }
// }