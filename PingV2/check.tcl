init
halt
wait_halt 2000
verify_image ping-v2.bin 0 bin
set state [read_memory 0x20000084 8 2]
set counts [read_memory 0x20000068 32 7]
echo "READY REVISION $state"
echo "RX ARP ICMP_TX [lrange $counts 0 2]"
echo "IPV4_LOCAL PING_RX TX_OK TX_ERREUR [lrange $counts 3 6]"
echo [get_reg {pc}]
resume
shutdown
