function d = date()
  m = ["Jan" "Feb" "Mar" "Apr" "May" "Jun" "Jul" "Aug" "Sep" "Oct" "Nov" "Dec"];
  t = getdate();
  d = msprintf("%02d-%s-%d", t(6), m(t(2)), t(1));
endfunction
