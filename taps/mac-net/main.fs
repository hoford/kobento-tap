\ mac-net: implements net.link@1.   caps: system.net system.wifi
\ Throughput is computed here from byte deltas and the time between samples.

variable last-ms

rc: rssi>quality ( F: dbm -- pct )     \ 2 x (dBm + 100), clamped: -100 dBm = 0 %, -50 dBm = 100 %
  100e f+ 2e f* 0e 100e fclamp ;

: wifi ( -- )
  wifi-rssi dup #wifi_rssi n>field
  dup ?dup 0= if -100 then s>f rssi>quality #wifi_quality f>field   \ 0 = unknown
  wifi-ssid dup s-len 0= if drop s" Wi-Fi" then
  s"  · " s+ swap n>str s+ s"  dBm" s+ #wifi_text s>field ;

: sample ( -- )
  ms dup last-ms @ - s>f 1000e f/ last-ms !       ( F: dt-seconds )
  net-delta                                        ( F: dt rx tx )
  frot fdup f0= if fdrop 1e then                   ( F: rx tx dt )
  fswap fover f/                                   ( F: rx dt tx/dt )
  fdup #tx_rate f>field  u:Bps st:short fmt-unit #tx_text s>field
  f/ fdup #rx_rate f>field  u:Bps st:short fmt-unit #rx_text s>field
  net-ip #ip s>field
  net-if #ifname s>field
  wifi
  commit ;

: main ( -- )
  ms last-ms !  net-delta fdrop fdrop             \ prime the counters
  ['] sample cfg:interval every drop ;
