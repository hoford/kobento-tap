\ conformance prelude
: .n ( n -- ) log-n ;
: .f ( F: r -- ) log-f ;
: .s ( s -- ) 1 log ;
: main 0 begin 1+ s" 0123456789" keep drop dup .n again ;
