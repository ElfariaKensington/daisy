# An indirect call or jump whose target (r9d) is outside the calling image's own code: a native entry stub or new code
# is taken as it is (this binary is linked above 0xa0000000); anything else is looked up in the other images.
.intel_syntax noprefix
.text
.globl _m32_indirect
_m32_indirect:
    cmp r9d, 0xa0000000
    jb 1f
    jmp r9
1:  push rax
    push rcx
    push rdx
    push rsi
    push rdi
    mov rsi, rsp
    and rsp, -16
    push rsi
    push rsi
    mov edi, r9d
    call _m32_code
    mov r9, rax
    pop rsi
    pop rsi
    mov rsp, rsi
    pop rdi
    pop rsi
    pop rdx
    pop rcx
    pop rax
    jmp r9

# The same call into program code, for a callee that returns a float: its result is left in x87 st0, which a C
# caller declared as returning long double reads directly (nothing between the callee's ret and here touches x87).
.globl _m32_call_game_fp
_m32_call_game_fp:
    jmp _pe2_call_game
