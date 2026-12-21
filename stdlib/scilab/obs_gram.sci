function G = obs_gram(A, C, dom)
  if argn(2) == 1 then dom = A.dt; [A, B, C] = abcd(A); elseif argn(2) < 3 then dom = "c"; end
  if dom == [] then dom = "c"; end
  G = lyap(A, -C' * C, dom);
endfunction
