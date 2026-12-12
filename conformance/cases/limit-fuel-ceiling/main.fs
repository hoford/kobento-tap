\ conformance prelude
: .n ( n -- ) log-n ;
: .f ( F: r -- ) log-f ;
: .s ( s -- ) 1 log ;
: spin begin again ;
: main ['] spin catch .n ;
