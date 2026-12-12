; Watcom 386 register-call bridges used by the game adapters.
; Only EAX and EDX pass arguments to these two-parameter functions.
; Watcom can keep caller data live in EBX and ECX while the nested
; game call consumes those registers as its third and fourth arguments.
        .386
        .model flat
_TEXT   segment dword public use32 'CODE'

; ow_regs9_neutral(fn EAX, args EDX) -> EAX. Calls a game
; function with ow_cb_args (eax/edx/ebx/ecx + 5 stack words)
; and restores ESP from EBP afterwards, so the callee's own
; stack cleanup (ret N for any N, including plain ret) can
; neither leak nor over-pop. Watcom callees preserve
; ESI/EDI/EBP; EDI holds the target only until the call.
        public ow_regs9_neutral_
ow_regs9_neutral_ proc near
        push    ebx
        push    ecx
        push    esi
        push    edi
        push    ebp
        mov     ebp, esp
        mov     edi, eax
        mov     esi, edx
        push    dword ptr 20h[esi]
        push    dword ptr 1ch[esi]
        push    dword ptr 18h[esi]
        push    dword ptr 14h[esi]
        push    dword ptr 10h[esi]
        mov     eax, dword ptr [esi]
        mov     ebx, dword ptr 8[esi]
        mov     ecx, dword ptr 0ch[esi]
        mov     edx, dword ptr 4[esi]
        call    edi
        mov     esp, ebp
        pop     ebp
        pop     edi
        pop     esi
        pop     ecx
        pop     ebx
        ret
ow_regs9_neutral_ endp

; ow_regs14_neutral(fn EAX, args EDX) -> EAX: batch 131
; wide variant with ow_cb_args10 (10 stack words).
        public ow_regs14_neutral_
ow_regs14_neutral_ proc near
        push    ebx
        push    ecx
        push    esi
        push    edi
        push    ebp
        mov     ebp, esp
        mov     edi, eax
        mov     esi, edx
        push    dword ptr 34h[esi]
        push    dword ptr 30h[esi]
        push    dword ptr 2ch[esi]
        push    dword ptr 28h[esi]
        push    dword ptr 24h[esi]
        push    dword ptr 20h[esi]
        push    dword ptr 1ch[esi]
        push    dword ptr 18h[esi]
        push    dword ptr 14h[esi]
        push    dword ptr 10h[esi]
        mov     eax, dword ptr [esi]
        mov     ebx, dword ptr 8[esi]
        mov     ecx, dword ptr 0ch[esi]
        mov     edx, dword ptr 4[esi]
        call    edi
        mov     esp, ebp
        pop     ebp
        pop     edi
        pop     esi
        pop     ecx
        pop     ebx
        ret
ow_regs14_neutral_ endp

_TEXT   ends
        end
