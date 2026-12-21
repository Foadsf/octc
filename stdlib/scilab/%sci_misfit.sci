function e = %sci_misfit(p, G, Z)
  e = [];
  for i = 1:size(Z, 2)
    g = G(p, Z(:, i));
    e = [e; g(:)];
  end
endfunction
