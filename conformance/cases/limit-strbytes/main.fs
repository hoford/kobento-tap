\ conformance prelude
: .n ( n -- ) log-n ;
: .f ( F: r -- ) log-f ;
: .s ( s -- ) 1 log ;
: grow ( s -- s ) dup s+ ;
: main s" abcd" grow .s  s" abcd" grow grow .s  s" abcd" grow grow grow .s ;
