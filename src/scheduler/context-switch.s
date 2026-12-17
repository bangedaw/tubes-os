; src/scheduler/context-switch.s
global process_context_switch

; void process_context_switch(struct Context *prev_context, struct Context *next_context);
process_context_switch:
    ; Stack layout saat fungsi dipanggil (cdecl convention):
    ; [esp + 0] -> Return Address (EIP caller / instruksi selanjutnya di scheduler)
    ; [esp + 4] -> prev_context (struct Context*)
    ; [esp + 8] -> next_context (struct Context*)

    ; 1. Ambil pointer prev_context dan next_context
    mov eax, [esp + 4]  ; EAX = prev_context
    mov edx, [esp + 8]  ; EDX = next_context

    ; --- SIMPAN CONTEXT PROSES LAMA (ke prev_context) ---

    ; Simpan General Purpose Registers
    ; Offset disesuaikan dengan urutan struct Context di process.h
    mov [eax + 0],  edi
    mov [eax + 4],  esi
    mov [eax + 8],  ebp
    ; Simpan ESP saat ini (sebelum return, tapi menunjuk ke return address)
    ; Kita akan sesuaikan nanti agar menunjuk ke stack frame yang benar
    mov [eax + 12], esp 
    mov [eax + 16], ebx
    mov [eax + 20], edx ; Note: EDX aslinya mungkin berubah, tapi untuk context switch kooperatif ini ok.
    mov [eax + 24], ecx
    mov [eax + 28], eax ; Simpan EAX (pointer prev_context) sebagai dummy

    ; Simpan EFLAGS
    pushfd
    pop ecx
    mov [eax + 40], ecx

    ; Simpan EIP (Instruction Pointer)
    ; EIP proses lama adalah Return Address yang ada di top of stack [esp]
    mov ecx, [esp]
    mov [eax + 32], ecx 

    ; Simpan CS (Code Segment)
    mov [eax + 36], cs

    ; --- MUAT CONTEXT PROSES BARU (dari next_context) ---
    
    ; 1. Switch Page Directory (CR3)
    ; Offset 52 adalah page_directory_phys_addr (alamat fisik untuk CR3)
    mov ecx, [edx + 52]
    mov cr3, ecx        ; PENTING: Ini mengganti Virtual Address Space!

    ; 2. Restore General Purpose Registers
    mov edi, [edx + 0]
    mov esi, [edx + 4]
    mov ebp, [edx + 8]
    mov ebx, [edx + 16]
    ; EAX, ECX, EDX belakangan

    ; 3. Restore Stack Pointer (ESP)
    mov esp, [edx + 12]

    ; 4. Restore EFLAGS HANYA setelah stack sudah pindah. Dulu popfd dilakukan
    ;    sebelum 'mov esp': untuk proses baru (IF=1) sebuah IRQ bisa masuk di antara
    ;    keduanya, saat CR3 & current_process sudah milik proses baru tetapi ESP masih
    ;    stack proses lama -> scheduler bersarang menyimpan konteks yang rusak -> panic.
    push dword [edx + 40]
    popfd

    ; 5. Siapkan EIP untuk 'ret'
    ; Kita push EIP target ke stack, lalu lakukan ret.
    mov ecx, [edx + 32]
    push ecx

    ; 6. Restore sisa register
    mov eax, [edx + 28]
    mov ecx, [edx + 24]
    mov edx, [edx + 20]

    ; 7. Lompat ke instruksi proses selanjutnya
    ret