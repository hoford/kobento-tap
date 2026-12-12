\ conformance prelude
: .n ( n -- ) log-n ;
: .f ( F: r -- ) log-f ;
: .s ( s -- ) 1 log ;
: later ( -- ) ms .n epoch .n rand .n ;
: main ms .n epoch .n tz .n rand .n rand .n rand .n ['] later 1500 after drop ;
