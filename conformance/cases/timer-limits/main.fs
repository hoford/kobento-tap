\ conformance prelude
: .n ( n -- ) log-n ;
: .f ( F: r -- ) log-f ;
: .s ( s -- ) 1 log ;
: tick ms .n ;
: main ['] tick 1 every drop  ['] tick 1000 every drop  ['] tick 1000 every drop ;
