; phd_SetItemMatrix is a native leaf with a stronger preservation contract
; than the public Windows x64 ABI. All nine supported TR1-3 builds leave R8
; and XMM0-5 untouched. S_DrawPickup carries its object number in R8 across
; this call; entering a normal C++ detour directly corrupts that object id.
; Keep those registers, and pass the real game return address to the helper
; so its Classic DrawLara-only gate still sees the original call site.
option casemap:none
EXTERN Detour_ClassicItemMatrix:PROC
.code
ClassicItemMatrixBridge PROC FRAME
    sub rsp, 98h
    .allocstack 98h
    .endprolog
    mov [rsp+20h], r8
    movdqu [rsp+30h], xmm0
    movdqu [rsp+40h], xmm1
    movdqu [rsp+50h], xmm2
    movdqu [rsp+60h], xmm3
    movdqu [rsp+70h], xmm4
    movdqu [rsp+80h], xmm5
    mov r8, [rsp+98h]
    call Detour_ClassicItemMatrix
    mov r8, [rsp+20h]
    movdqu xmm0, [rsp+30h]
    movdqu xmm1, [rsp+40h]
    movdqu xmm2, [rsp+50h]
    movdqu xmm3, [rsp+60h]
    movdqu xmm4, [rsp+70h]
    movdqu xmm5, [rsp+80h]
    add rsp, 98h
    ret
ClassicItemMatrixBridge ENDP
END
