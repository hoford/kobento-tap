\ conformance prelude
: .n ( n -- ) log-n ;
: .f ( F: r -- ) log-f ;
: .s ( s -- ) 1 log ;
: got ( resp status -- )
  dup .n 200 <> if drop exit then
  dup resp-body .s
  resp-json throw >r
  r@ s" temp" j@ throw j>f throw .f
  r@ s" name" j@ throw j>s throw .s
  r@ s" list" j@ throw j-len .n
  r@ s" list" j@ throw 2 j-at throw j>n throw .n
  r@ s" deep.x[0].y" j@ throw j>n throw .n
  r@ s" nope" j@ .n .n
  r@ s" name" j@ throw j>f .n .f
  r@ s" temp" #f jf>field .n
  r> drop commit ;
: other ( resp status -- ) .n resp-json .n .n ;
: req ( url -- ) GET swap http throw ['] got swap send .n ;
: req2 ( url -- ) GET swap http throw ['] other swap send .n ;
: main
  s" https://api.example.com/ok" req
  s" https://api.example.com/500" req
  s" https://api.example.com/bad" req2
  s" https://api.example.com/down" req2
  GET s" https://evil.example.org/" http .n .n
  GET s" ftp://api.example.com/" http .n .n
  s" [10, [20, 30], true, null]" json-parse .n dup j-len .n 1 j-at .n j-len .n
  s" [1,2" json-parse .n .n ;
