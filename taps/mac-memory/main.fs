\ mac-memory: implements sys.memory@1.   caps: system.mem
\ Sends bytes; the document derives the percentage itself (rc: pct-of, lowered by tapc).

: poll ( -- )
  mem-used  fdup #used f>field   u:bytes st:short fmt-unit #used_text  s>field
  mem-total fdup #total f>field  u:bytes st:short fmt-unit #total_text s>field
  swap-used u:bytes st:short fmt-unit s"  swap" s+ #swap_text s>field
  commit ;

: main ( -- )  poll  ['] poll cfg:interval every drop ;
