\ conformance prelude
: .n ( n -- ) log-n ;
: .f ( F: r -- ) log-f ;
: .s ( s -- ) 1 log ;
: got ( resp status -- ) .n drop ;
: one ( -- ) GET s" https://api.example.com/ok" http throw ['] got swap send .n ;
: later ( -- ) s" a minute on" .s one one ;
: main one one one one ['] later 60000 after drop ;
