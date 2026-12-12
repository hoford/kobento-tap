\ mac-cpu: implements sys.cpu@1.   caps: system.cpu
\ Keeps a 30-sample history in its own data arena and emits it as a list.

create hist #hist.cap floats allot        \ ring of the last 30 loads, oldest first

: shift ( F: r -- )                        \ drop the oldest sample, append r
  #hist.cap 1- 0 do
    hist i 1+ floats + f@  hist i floats + f!
  loop
  hist #hist.cap 1- floats + f! ;

: emit-hist ( -- )
  #hist.cap 0 do  hist i floats + f@  i #hist.v f>item  loop
  #hist.cap #hist list-n! ;

: emit-cores ( n -- )
  #core.cap min
  dup 0 > if  dup 0 do  i cpu-core  i #core.v f>item  loop  then
  #core list-n! ;

: sample ( -- )
  cpu-sample  dup #cores n>field
  cpu-load fdup #load f>field
  fdup u:pct st:short fmt-unit #load_text s>field
  shift emit-hist
  emit-cores
  commit ;

: main ( -- )
  cpu-sample drop                          \ prime: loads are deltas between samples
  ['] sample cfg:interval every drop ;
