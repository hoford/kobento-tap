\ benchmark prelude
: .n ( n -- ) log-n ;
: .f ( F: r -- ) log-f ;
variable k
: frame ( -- )
  1 k +!  k @ dup #n n>field  s>f 0.5e f* #f f>field
  8 0 do k @ i + s>f i #items.v f>item loop  8 #items list-n!
  commit ;
: main ['] frame 10 every drop ;
