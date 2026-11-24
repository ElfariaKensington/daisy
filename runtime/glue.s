# Native <-> rewritten-code glue. Rewritten code: r15 = TEB, r10/r11 scratch, 32-bit stack
# below 4 GB. r13 holds the native stack pointer while game code runs.
.intel_syntax noprefix
.text

# uint64_t pe2_call_game(uint64_t newaddr, const uint32_t *args, uint32_t nargs,
#                        uint64_t stacktop, uint64_t table, uint64_t teb)        returns edx:eax
.globl _pe2_call_game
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
    # record {native rsp, game esp} in the TEB call chain (TEB+0x1000: count, entries of 16 bytes at +0x1008)
    mov eax, dword ptr [r15 + 0x1000]
    mov r11d, eax
    shl r11, 4
    mov qword ptr [r15 + r11 + 0x1008], r13
    mov dword ptr [r15 + r11 + 0x1010], esp
    inc eax
    mov dword ptr [r15 + 0x1000], eax
    xor ebx, ebx
    xor ecx, ecx
    xor edx, edx
    xor esi, esi
    xor edi, edi
    xor ebp, ebp
    cld
    jmp r12
3:  # A C++ catch can jump out of a callback past native frames, so r13 may be stale. Entries whose game esp is
    # below the current esp belong to abandoned inner calls; pop them, then the top entry is this call.
    mov r10d, dword ptr [r15 + 0x1000]
4:  cmp r10d, 2
    jb 5f
    lea r11d, [r10d - 2]
    shl r11, 4
    cmp dword ptr [r15 + r11 + 0x1010], esp
    jae 5f
    dec r10d
    jmp 4b
5:  dec r10d
    mov dword ptr [r15 + 0x1000], r10d
    shl r10, 4
    mov rsp, qword ptr [r15 + r10 + 0x1008]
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

# Native function bridge, entered from a stub with r10d = native index, [esp] = return address, args above.
# Preserves the game's ebx/esi/edi/ebp (SysV preserves rbx/rbp; rsi/rdi are saved here). Pops 4 + argbytes.
.globl _pe2_bridge
_pe2_bridge:
    push rsi
    push rdi
    mov rsi, rsp
    and rsp, -16
    push r10
    push rsi
    mov edi, r10d
    add rsi, 20
    call _pe2_dispatch
    pop rsi
    pop r10
    mov rsp, rsi
    pop rdi
    pop rsi
    mov rdx, rax
    shr rdx, 32
    mov eax, eax
    cmp dword ptr [r15 + 0xff8], 0
    je 1f
    mov dword ptr [r15 + 0xff8], 0
    fld qword ptr [r15 + 0xff0]
1:  lea r11, [rip + _pe2_argbytes]
    mov r11d, dword ptr [r11 + r10*4]
    mov r10d, dword ptr [esp]
    lea esp, [esp + r11d + 4]
    jmp r10

# Unresolved import: r10d = index into the missing-name table.
.globl _pe2_missing
_pe2_missing:
    and rsp, -16
    mov edi, r10d
    call _pe2_missing_c
    ud2

.macro stubs name, count, target
.globl \name
.p2align 4
\name:
.set idx, 0
.rept \count
    .byte 0x41, 0xba
    .long idx
    jmp \target
    .p2align 4
    .set idx, idx+1
.endr
.endm
stubs _pe2_native_tab, 16384, _pe2_bridge
stubs _pe2_missing_tab, 4096, _pe2_missing
