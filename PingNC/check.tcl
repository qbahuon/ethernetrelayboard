init
halt
wait_halt 2000
verify_image nc1601-ping.bin 0 bin
set state [read_memory 0x20000074 8 2]
set counts [read_memory 0x20000068 32 3]
echo "READY REVISION $state"
echo "RX ARP ICMP $counts"
echo [get_reg {pc}]
resume
shutdown
