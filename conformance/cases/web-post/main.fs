\ conformance prelude
: .n ( n -- ) log-n ;
: .f ( F: r -- ) log-f ;
: .s ( s -- ) 1 log ;
: got ( resp status -- ) .n drop ;
: main POST s" https://api.example.com/ok" http throw >r
  s" application/json" s" Content-Type" r@ req-header  s" {}" r@ req-body
  ['] got r> send .n ;
