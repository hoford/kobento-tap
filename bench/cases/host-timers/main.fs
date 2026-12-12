\ benchmark prelude
: .n ( n -- ) log-n ;
: .f ( F: r -- ) log-f ;
variable hits
: hit ( -- ) 1 hits +! ;
: report ( -- ) hits @ .n ;
: main 16 0 do ['] hit 10 every drop loop ['] report act:stop on-action ;
