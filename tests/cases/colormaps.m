% jet and viridis exactly as Octave computes them (row values, lengths, small sizes)
for n = [1 2 3 4 5 7 8 10 17 64 256]
  J = jet (n);
  printf ("jet(%d): %s sum %.17g\n", n, mat2str (size (J)), sum (J(:) .* (1:numel (J))'));
end
printf ("%.17g %.17g %.17g\n", jet (10)');
for n = [1 2 5 64 100 256]
  V = viridis (n);
  printf ("viridis(%d): %s sum %.17g\n", n, mat2str (size (V)), sum (V(:) .* (1:numel (V))'));
end
printf ("%.17g %.17g %.17g\n", viridis (5)');
V = viridis (256);
printf ("%.8f %.8f %.8f\n", V([1 128 256], :)');
r = ind2rgb (uint8 ([0 1 2; 100 200 255]), jet (256));
printf ("%.17g\n", r(:, :, 2));
