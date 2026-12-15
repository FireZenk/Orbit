/* kmod/orbitctl.prx embedded in the EBOOT (see src/slide.c) */
    .section .rodata
    .balign 64
    .global orbitctl_prx
orbitctl_prx:
    .incbin "kmod/orbitctl.prx"
orbitctl_prx_end:
    .balign 4
    .global size_orbitctl_prx
size_orbitctl_prx:
    .word orbitctl_prx_end - orbitctl_prx
