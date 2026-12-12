\ conformance prelude
: .n ( n -- ) log-n ;
: .f ( F: r -- ) log-f ;
: .s ( s -- ) 1 log ;
create re 16 floats allot  create im 16 floats allot  create mag 8 floats allot  create sig 16 floats allot
: clear ( -- ) re 16 0e vfill  im 16 0e vfill ;
: show ( addr n -- ) 0 do dup i floats + f@ .f loop drop ;
: main
  clear 1e re f!  re im 8 fft .n  re 8 show
  clear 8 0 do i s>f 0.7853981633974483e f* fsin re i floats + f! loop
  re sig 8 vcopy
  re im 8 fft .n  re 4 show  im 4 show
  re im 8 ifft .n  re 8 show
  sig mag 8 fft-mag .n  mag 4 show
  re im 6 fft .n  re im 16 fft .n  re im 1 fft .n ;
