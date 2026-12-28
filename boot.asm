MBALIGN  equ 1 << 0
MEMINFO  equ 1 << 1
VIDINFO  equ 1 << 2
FLAGS    equ MBALIGN | MEMINFO | VIDINFO
MAGIC    equ 0x1BADB002
CHECKSUM equ -(MAGIC + FLAGS)

section .multiboot
align 4
    dd MAGIC
    dd FLAGS
    dd CHECKSUM
    dd 0, 0, 0, 0, 0       ; unused address fields
    dd 0                   ; 0 = linear graphics mode
    dd 1024                ; width
    dd 768                 ; height
    dd 32                  ; bits per pixel

section .bss
align 16
stack_bottom:
    resb 16384             ; 16 KB kernel stack
stack_top:

section .text
global _start
extern kmain

_start:
    mov esp, stack_top
    push ebx               ; multiboot_info_t* pointer
    push eax               ; multiboot magic (0x2BADB002)
    call kmain
.hang:
    cli
    hlt
    jmp .hang
