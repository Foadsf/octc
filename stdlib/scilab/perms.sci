function m = perms(v)
  // all permutations, one per row, in reverse lexicographic order of the positions
  v = matrix(v, 1, -1);
  n = size(v, "*");
  if n <= 1 then m = v; return; end
  m = [];
  for i = n:-1:1
    w = v; w(i) = [];
    q = perms(w);
    m = [m; [v(i) * ones(size(q, 1), 1), q]];
  end
endfunction
