/* Equatorial basis and velocity from losehu tle/sgp.c, topocentric axes from
 * tle/eci.c. Include the rotating observer in the signed range rate. */
double sn = sin(OMEGA_k), cn = cos(OMEGA_k), ci = cos(i_k), si = sin(i_k);
double su = sin(u_k), cu = cos(u_k);
double ux = cn*cu - sn*ci*su, uy = sn*cu + cn*ci*su, uz = si*su;
double vx = -cn*su - sn*ci*cu, vy = -sn*su + cn*ci*cu, vz = si*cu;
double rkm = r_k * XKMPER;
double x = rkm*ux, y = rkm*uy, z = rkm*uz;
double dx = XKMPER/60*(r_dot_k*ux + r_f_dot_k*vx);
double dy = XKMPER/60*(r_dot_k*uy + r_f_dot_k*vy);
double dz = XKMPER/60*(r_dot_k*uz + r_f_dot_k*vz);
double theta_obs = epoch_gmst + minutes_since_epoch*0.004375269513 + longitude;
double ct = cos(theta_obs), st = sin(theta_obs), sl = sin(latitude), cl = cos(latitude);
double re = 6378.137 / sqrt(1 - 0.006694379991*sl*sl);
double ox = (re + height_km)*cl*ct, oy = (re + height_km)*cl*st;
double rx = x-ox, ry = y-oy, rz = z-(re*0.993305620009 + height_km)*sl;
double east = -st*rx + ct*ry, radial = ct*rx + st*ry;
double north = -sl*radial + cl*rz, up = cl*radial + sl*rz;
double horizontal = sqrt(east*east + north*north);
double range = sqrt(horizontal*horizontal + up*up);
double azimuth = atan2(east,north);
double elevation = atan2(up,horizontal);
double rate = ((dx + 0.00007292115*oy)*rx + (dy - 0.00007292115*ox)*ry + dz*rz)/range;
double plot_x = sin(azimuth)*(1 - fabs(elevation) / (M_PI/2));
double plot_y = cos(azimuth)*(1 - fabs(elevation) / (M_PI/2));
