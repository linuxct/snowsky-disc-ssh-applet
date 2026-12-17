.section .rodata
.balign 4
.global server, server_end, service
server:
.incbin ".build/dropbearmulti"
server_end:
service:
.incbin ".build/S97disc-ssh"
.byte 0
.section .note.GNU-stack,"",@progbits
