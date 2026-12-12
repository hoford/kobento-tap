\ conformance prelude
: .n ( n -- ) log-n ;
: .f ( F: r -- ) log-f ;
: .s ( s -- ) 1 log ;
: got ( resp status -- ) .n resp-json .n s" a" j@ .n j>n .n .n ;
: main GET s" https://api.example.com/x" http .n ['] got swap send .n ;
