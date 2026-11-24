# Native <-> rewritten-code glue. Rewritten code uses r14 = translation table, r15 = TEB, r10/r11 scratch,
# and runs on a 32-bit stack below 4 GB. r13 holds the native stack while game code runs (game code never
# touches r8-r15 except r10/r11/r14/r15).
.intel_syntax noprefix
.text
.globl _pe2_call_game
# uint64_t pe2_call_game(uint64_t newaddr, const uint32_t *args, uint32_t nargs,
#                        uint64_t stacktop, uint64_t table, uint64_t teb)   returns edx:eax
_pe2_call_game:
    push rbp
    mov rbp, rsp
    push rbx
    push r12
    push r13
    push r14
    push r15
    sub rsp, 8
    mov r13, rsp
    mov r14, r8
    mov r15, r9
    mov r12, rdi
    mov rsp, rcx
    mov eax, edx
1:  test eax, eax
    jz 2f
    dec eax
    mov r11d, dword ptr [rsi + rax*4]
    lea esp, [esp - 4]
    mov dword ptr [esp], r11d
    jmp 1b
2:  lea r11, [rip + 3f]
    lea esp, [esp - 4]
    mov dword ptr [esp], r11d
    xor ebx, ebx
    xor ecx, ecx
    xor edx, edx
    xor esi, esi
    xor edi, edi
    xor ebp, ebp
    cld
    jmp r12
3:  mov rsp, r13
    mov edx, edx
    shl rdx, 32
    mov eax, eax
    or rax, rdx
    add rsp, 8
    pop r15
    pop r14
    pop r13
    pop r12
    pop rbx
    pop rbp
    ret

# Every unresolved import slot points at a stub: mov r10d, <index>; movabs r11, _pe2_missing; jmp r11
.globl _pe2_missing
_pe2_missing:
    mov rsp, r13
    and rsp, -16
    mov edi, r10d
    call _pe2_missing_c
    ud2
