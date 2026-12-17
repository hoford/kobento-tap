\ conformance prelude
: .n ( n -- ) log-n ;
: .f ( F: r -- ) log-f ;
: .s ( s -- ) 1 log ;
: photos ( j ior -- ) .n dup j-len .n  dup 1 j-at throw s" url" j@ throw j>s throw .s  1 j-at throw s" h" j@ throw j>n throw .n ;
: main  s" https://photos.app.goo.gl/x" ['] photos gphotos-album .n ;
