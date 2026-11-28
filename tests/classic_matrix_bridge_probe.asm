option casemap:none
.data
seenPrevious QWORD 0
seenCurrent QWORD 0
seenCaller QWORD 0
seenAlignment QWORD 0
.code
; Mimic a legal C++ helper: overwrite every extra native-preserved register.
Detour_ClassicItemMatrix PROC
    mov seenPrevious, rcx
    mov seenCurrent, rdx
    mov seenCaller, r8
    mov rax, rsp
    and eax, 15
    mov seenAlignment, rax
    xor r8d, r8d
    pxor xmm0, xmm0
    pxor xmm1, xmm1
    pxor xmm2, xmm2
    pxor xmm3, xmm3
    pxor xmm4, xmm4
    pxor xmm5, xmm5
    ret
Detour_ClassicItemMatrix ENDP

; Call either the bridge (must pass) or the old direct helper (must fail).
ProbeClassicMatrix PROC FRAME
    sub rsp, 28h
    .allocstack 28h
    .endprolog
    mov rax, rcx
    mov ecx, 111h
    mov edx, 222h
    mov r8, 123456789ABCDEF0h
    pcmpeqd xmm0, xmm0
    pcmpeqd xmm1, xmm1
    pcmpeqd xmm2, xmm2
    pcmpeqd xmm3, xmm3
    pcmpeqd xmm4, xmm4
    pcmpeqd xmm5, xmm5
    call rax
returned:
    xor r10d, r10d
    mov rax, 123456789ABCDEF0h
    cmp r8, rax
    je r8ok
    or r10d, 1
r8ok:
    pmovmskb eax, xmm0
    cmp eax, 0ffffh
    jne xmmBad
    pmovmskb eax, xmm1
    cmp eax, 0ffffh
    jne xmmBad
    pmovmskb eax, xmm2
    cmp eax, 0ffffh
    jne xmmBad
    pmovmskb eax, xmm3
    cmp eax, 0ffffh
    jne xmmBad
    pmovmskb eax, xmm4
    cmp eax, 0ffffh
    jne xmmBad
    pmovmskb eax, xmm5
    cmp eax, 0ffffh
    je xmmOk
xmmBad:
    or r10d, 2
xmmOk:
    cmp seenPrevious, 111h
    jne argsBad
    cmp seenCurrent, 222h
    je argsOk
argsBad:
    or r10d, 4
argsOk:
    lea rax, returned
    cmp seenCaller, rax
    je callerOk
    or r10d, 8
callerOk:
    cmp seenAlignment, 8
    je alignmentOk
    or r10d, 16
alignmentOk:
    mov eax, r10d
    add rsp, 28h
    ret
ProbeClassicMatrix ENDP
END
