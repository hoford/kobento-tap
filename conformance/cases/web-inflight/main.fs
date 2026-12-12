\ conformance prelude
: .n ( n -- ) log-n ;
: .f ( F: r -- ) log-f ;
: .s ( s -- ) 1 log ;
: got ( resp status -- ) s" got" .s .n drop ;
: one ( url -- ) GET swap http throw ['] got swap send .n ;
: main s" https://api.example.com/big" one  s" https://api.example.com/ok" one ;
