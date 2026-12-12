\ conformance prelude
: .n ( n -- ) log-n ;
: .f ( F: r -- ) log-f ;
: .s ( s -- ) 1 log ;
create a 8 floats allot  create b 8 floats allot
: fill ( -- ) 8 0 do i s>f 1.5e f* i 3 mod s>f f- a i floats + f! loop ;
: main fill
  a 8 vsum .f  a 8 vmean .f  a 8 vmin .f  a 8 vmax .f  a 8 vrms .f  a 8 vstd .f
  a 0 vmean .f  a 0 vmin .f
  a b 8 vcopy  b 8 2e vscale  b 8 vsum .f   b 3 9e vfill  b 8 vsum .f
  a a 4 + 4 vcopy  a 8 vsum .f ;
