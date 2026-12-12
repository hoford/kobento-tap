\ conformance prelude
: .n ( n -- ) log-n ;
: .f ( F: r -- ) log-f ;
: .s ( s -- ) 1 log ;
: main 20e u:degC st:long fmt-unit .s  100e u:kmh st:short fmt-unit .s  -40e u:degC st:short fmt-unit .s ;
