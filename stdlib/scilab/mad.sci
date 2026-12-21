function r = mad(x)
  r = mean(abs(x - mean(x)));
endfunction
