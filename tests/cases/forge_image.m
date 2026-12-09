% Forge "image" package: median / order filters and connected-component labelling
pkg load image
A = magic (6);
disp (medfilt2 (A))
disp (medfilt2 (A, [3 5], 'symmetric'))
disp (medfilt2 (A, [2 2]))
disp (ordfilt2 (A, 1, true (3), 'replicate'))
disp (ordfilt2 (A, 9, ones (3, 3)))
B = reshape (mod ((1:42) * 7, 11), 6, 7) / 3;
disp (medfilt2 (B, [5 5], 'symmetric'))
printf ('%s\n', class (medfilt2 (uint8 (A))));
disp (medfilt2 (uint8 (A)))
bw = logical ([1 1 0 0 1; 0 1 0 1 1; 0 0 0 0 0; 1 0 1 1 0; 1 0 0 1 1]);
[L, n] = bwlabel (bw);
disp (L); disp (n)
[L4, n4] = bwlabel (bw, 4);
disp (L4); disp (n4)
printf ('%s\n', class (L));
V = false (3, 3, 3); V(1, 1, 1) = true; V(2, 2, 2) = true; V(3, 3, 1) = true; V(3, 3, 3) = true;
[L3, n3] = bwlabeln (V);
disp (squeeze (L3(3, 3, :))'); disp (n3)
[L6, n6] = bwlabeln (V, 6);
disp (n6)
disp (bwlabel (zeros (2, 3)))
R = __spatial_filtering__ (padarray (A, [1 1], 'replicate'), true (3), 'range', zeros (3), 0);
disp (R)
S = __spatial_filtering__ (padarray (A, [1 1], 'symmetric'), true (3), 'std', zeros (3), 0);
printf ('%.10f\n', S(2:3, 2:3));
