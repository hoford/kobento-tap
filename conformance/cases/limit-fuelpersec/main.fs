\ conformance prelude
: .n ( n -- ) log-n ;
: .f ( F: r -- ) log-f ;
: .s ( s -- ) 1 log ;
: burn ( -- ) 0 100 0 do i + loop drop  ms .n ;
: main ['] burn 10 every drop ;
