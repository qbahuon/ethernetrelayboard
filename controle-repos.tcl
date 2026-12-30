init
halt
wait_halt 2000
set a [lindex [read_memory 0x2000005c 32 1] 0]
resume
sleep 500
halt
wait_halt 2000
set b [lindex [read_memory 0x2000005c 32 1] 0]
set ports [read_memory 0x20000060 32 5]
set regs [get_reg {pc}]
echo "COMPTEUR_A $a"
echo "COMPTEUR_B $b"
echo "PORTS $ports"
echo $regs
if {$a == $b || [llength $ports] != 5 || ([dict get $regs pc] >= 0x1000)} {
    echo "ECHEC EXECUTION"
    shutdown error
    return
}
foreach p $ports {
    if {$p > 255 || $p < 0} {
        echo "ECHEC PORTS"
        shutdown error
        return
    }
}
resume
echo "EXECUTION OK"
shutdown
