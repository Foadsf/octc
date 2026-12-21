function nyquist(sys, varargin)
  [f, r] = %sci_frange(sys, varargin);
  %sci_grp(); %gui_plot(real(r), imag(r), "b"); %gui_plot(real(r), -imag(r), "r"); %gui_plot(-1, 0, "k+");
  xgrid(-1); title("Nyquist plot"); xlabel("Real part"); ylabel("Imaginary part");
endfunction
