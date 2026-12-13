\ conformance prelude
: .n ( n -- ) log-n ;
: .f ( F: r -- ) log-f ;
: .s ( s -- ) 1 log ;
: main loc-ok .n loc-lat .f loc-lon .f loc-acc .f loc-age .n loc-place s-len .n ;
