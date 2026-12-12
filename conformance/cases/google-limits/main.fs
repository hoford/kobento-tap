\ conformance prelude
: .n ( n -- ) log-n ;
: .f ( F: r -- ) log-f ;
: .s ( s -- ) 1 log ;
: done ( j ior -- ) .n drop ;
: main 5 0 do ['] done gchat-spaces .n loop ;
