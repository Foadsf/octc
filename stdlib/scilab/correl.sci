function r = correl(x, y)
  dx = x(:) - mean(x); dy = y(:) - mean(y);
  r = sum(dx .* dy) / sqrt(sum(dx .^ 2) * sum(dy .^ 2));
endfunction
