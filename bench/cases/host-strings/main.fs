\ benchmark prelude
: .n ( n -- ) log-n ;
: .f ( F: r -- ) log-f ;
variable total
: work ( -- ) 0 100 0 do i n>str s" , " s+ s-len + loop total +! ;
: report ( -- ) total @ .n ;
: main ['] work 10 every drop ['] report act:stop on-action ;
