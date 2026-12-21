function c = clock()
  t = getdate(); c = [t([1, 2, 6, 7, 8]), t(9) + t(10) / 1000];
endfunction
