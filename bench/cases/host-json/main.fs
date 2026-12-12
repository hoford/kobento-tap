\ benchmark prelude
: .n ( n -- ) log-n ;
: .f ( F: r -- ) log-f ;
\ TapForth strings have no escapes, so the JSON text arrives as a canned HTTP response.
variable body  variable total
: walk ( -- n )
  body @ json-parse throw >r
  r@ s" vals" j@ throw j-len
  r@ s" vals" j@ throw 2 j-at throw j>n throw +
  r@ s" deep.a.b[2].c" j@ throw j>n throw +
  r@ s" name" j@ throw j>s throw s-len +
  r> drop ;
: work ( -- ) body @ if 0 50 0 do walk + loop total +! then ;
: got ( resp status -- ) drop resp-body keep body ! ;
: report ( -- ) total @ .n ;
: main GET s" https://api.example.com/doc" http throw ['] got swap send throw
  ['] work 10 every drop ['] report act:stop on-action ;
