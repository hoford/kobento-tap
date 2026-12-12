\ mac-device: implements sys.device@1.   caps: system.dev
\ Names change rarely; uptime, load and thermal state are polled.

: thermal>text ( n -- s )
  dup 0 = if drop s" Nominal" exit then
  dup 1 = if drop s" Fair" exit then
  2 = if s" Serious" else s" Critical" then ;

: poll ( -- )
  uptime dup #uptime n>field
  fmt-dur #uptime_text s>field
  loadavg fdup #load f>field
  2 f>str #load_text s>field
  thermal dup #thermal n>field
  thermal>text #thermal_text s>field
  commit ;

: main ( -- )
  dev-host  #host s>field
  dev-os    #os   s>field
  dev-chip  #chip s>field
  poll
  ['] poll cfg:interval every drop ;
