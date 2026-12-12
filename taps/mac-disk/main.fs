\ mac-disk: implements sys.disk@1.   caps: system.disk

: poll ( -- )
  disk-total fdup #total f>field
  disk-free  fdup #free  f>field
  fdup u:bytes st:short fmt-unit s"  free" s+ #free_text s>field   ( F: total free )
  fover u:bytes st:short fmt-unit s"  total" s+ #total_text s>field
  fover fswap f- fswap f/ 100e f* #used_pct f>field              \ (total-free)/total
  commit ;

: main ( -- )  poll  ['] poll cfg:interval every drop ;
