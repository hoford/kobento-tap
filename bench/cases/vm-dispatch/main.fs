\ benchmark prelude
: .n ( n -- ) log-n ;
: .f ( F: r -- ) log-f ;
: work ( -- ) 0 400000 0 do i xor 3 + loop .n ;
: main ['] work act:go on-action ;
