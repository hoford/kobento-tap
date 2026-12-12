\ conformance prelude
: .n ( n -- ) log-n ;
: .f ( F: r -- ) log-f ;
: .s ( s -- ) 1 log ;
: spin begin again ;
: tick ( -- ) s" tick" .s spin ;
: main ['] tick 100 every drop ['] spin catch .n ;
