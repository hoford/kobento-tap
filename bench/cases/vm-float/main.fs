\ benchmark prelude
: .n ( n -- ) log-n ;
: .f ( F: r -- ) log-f ;
: work ( -- ) 0e 1e 200000 0 do fswap 0.999e f* fover 0.001e f* f+ fswap 1.0000001e f* loop f+ .f ;
: main ['] work act:go on-action ;
