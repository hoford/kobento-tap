\ benchmark prelude
: .n ( n -- ) log-n ;
: .f ( F: r -- ) log-f ;
variable total
: key ( i -- s ) n>str ;
: fill ( -- ) 20 0 do i 7 * n>str i key kv! drop loop ;
: work ( -- ) 0 200 0 do i 20 mod key kv@ throw s-len + loop total +! ;
: report ( -- ) total @ .n ;
: main fill ['] work 10 every drop ['] report act:stop on-action ;
