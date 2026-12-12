\ conformance prelude
: .n ( n -- ) log-n ;
: .f ( F: r -- ) log-f ;
: .s ( s -- ) 1 log ;
: done ( j ior -- ) .n .n ;
: main g-account .n .s ['] done gchat-spaces .n ;
