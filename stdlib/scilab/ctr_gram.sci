function G = ctr_gram(A, B, dom)
  if argn(2) == 1 then dom = A.dt; [A, B] = abcd(A); elseif argn(2) < 3 then dom = "c"; end
  if dom == [] then dom = "c"; end
  G = lyap(A', -B * B', dom);
endfunction
