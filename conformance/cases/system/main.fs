\ conformance prelude
: .n ( n -- ) log-n ;
: .f ( F: r -- ) log-f ;
: .s ( s -- ) 1 log ;
: rows ( n -- ) 0 do i proc-name .s i proc-cpu .f i proc-mem .f loop ;
: core5 ( -- ) 5 cpu-core fdrop ;
: main
  dev-host .s dev-os .s dev-model .s dev-chip .s uptime .n loadavg .f thermal .n
  cpu-sample .n cpu-load .f 0 cpu-core .f
  cpu-sample .n cpu-load .f 0 cpu-core .f 1 cpu-core .f
  cpu-sample .n cpu-load .f 1 cpu-core .f  ['] core5 catch .n
  mem-total .f mem-used .f swap-used .f
  batt-pct .n batt-charging .n on-ac .n batt-mins .n
  disk-total .f disk-free .f
  net-ip .s net-if .s net-delta .f .f net-delta .f .f net-delta .f .f
  wifi-rssi .n wifi-ssid .s wifi-on .n
  3 sort:mem proc-top .n 3 rows
  10 sort:cpu proc-top .n 4 rows ;
