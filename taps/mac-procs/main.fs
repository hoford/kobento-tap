\ mac-procs: implements sys.procs@1.   caps: system.proc
\ The document's "sort" action toggles CPU / memory order; the Tap keeps that state.

variable order                                   \ sort:cpu or sort:mem

: sort-name ( -- s )  order @ sort:mem = if s" by memory" else s" by CPU" then ;

: row ( i -- )
  >r
  r@ proc-name 22 s-trunc  r@ #top.name     s>item
  r@ proc-cpu fdup         r@ #top.cpu      f>item
  u:pct st:short fmt-unit  r@ #top.cpu_text s>item
  r@ proc-mem u:bytes st:short fmt-unit  r> #top.mem_text s>item ;

: poll ( -- )
  #top.cap order @ proc-top
  dup 0 > if  dup 0 do  i row  loop  then
  #top list-n!
  sort-name #sort_text s>field
  commit ;

: toggle ( -- )
  order @ sort:cpu = if sort:mem else sort:cpu then order !
  poll ;

: main ( -- )
  sort:cpu order !
  #top.cap order @ proc-top drop                 \ prime: CPU % is a delta
  ['] poll cfg:interval every drop
  ['] toggle act:sort on-action ;
