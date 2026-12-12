\ benchmark prelude
: .n ( n -- ) log-n ;
: .f ( F: r -- ) log-f ;
: work ( -- ) 0e 100000 0 do i s>f 0.001e f* fdup fsin fswap fcos f* f+ loop .f ;
: main ['] work act:go on-action ;
