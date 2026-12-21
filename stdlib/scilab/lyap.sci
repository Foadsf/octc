function X = lyap(A, C, flag)
  // A'*X + X*A = C ("c") or A'*X*A - X = C ("d")
  if part(flag, 1) == "c" then X = sylv(A', A, C, "c"); else X = sylv(-A', A, -C, "d"); end
  if and(C == C') then X = (X + X') / 2; end
endfunction
