\ conformance prelude
: .n ( n -- ) log-n ;
: .f ( F: r -- ) log-f ;
: .s ( s -- ) 1 log ;
: main batt-pct .n batt-mins .n wifi-rssi .n mem-total .f dev-host s-len .n ;
