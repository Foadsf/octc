function sld = dscr(sl, dt)
  [A, B, C, D] = abcd(sl); n = size(A, 1); m = size(B, 2);
  E = expm([A, B; zeros(m, n + m)] * dt);
  sld = syslin(dt, E(1:n, 1:n), E(1:n, n+1:n+m), C, D);
endfunction
