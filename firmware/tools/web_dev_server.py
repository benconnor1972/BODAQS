"""Serve editable web sources locally and proxy logger operations on the same origin."""
import argparse
from http.client import HTTPConnection
from http.server import SimpleHTTPRequestHandler, ThreadingHTTPServer
from pathlib import Path
from urllib.parse import urlsplit


def main():
    parser=argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--logger',required=True,help='Logger URL, for example http://192.168.4.1')
    parser.add_argument('--port',type=int,default=8080)
    parser.add_argument('--source',type=Path,default=Path(__file__).resolve().parents[1]/'www/app')
    args=parser.parse_args()
    upstream=urlsplit(args.logger)
    if upstream.scheme!='http' or not upstream.hostname or upstream.path not in ('','/'):
        parser.error('--logger must be a plain HTTP origin')

    class Handler(SimpleHTTPRequestHandler):
        def __init__(self,*values,**options):
            super().__init__(*values,directory=str(args.source.resolve()),**options)

        def proxy(self):
            connection=HTTPConnection(upstream.hostname,upstream.port or 80,timeout=35)
            try:
                headers={key:value for key,value in self.headers.items() if key.lower() not in ('host','connection','accept-encoding')}
                connection.putrequest(self.command,self.path)
                for key,value in headers.items():connection.putheader(key,value)
                connection.endheaders()
                remaining=int(self.headers.get('Content-Length',0))
                while remaining:
                    chunk=self.rfile.read(min(16384,remaining))
                    if not chunk:raise OSError('Incomplete browser upload')
                    connection.send(chunk);remaining-=len(chunk)
                response=connection.getresponse()
                self.send_response(response.status)
                for key,value in response.getheaders():
                    if key.lower() not in ('connection','transfer-encoding','content-length'):
                        self.send_header(key,value)
                self.send_header('Connection','close');self.end_headers()
                while chunk:=response.read(16384):self.wfile.write(chunk)
                self.close_connection=True
            except (OSError,ValueError) as error:
                self.log_error('Logger proxy: %s',error)
                self.close_connection=True
            finally:connection.close()

        def do_GET(self):
            if self.path.startswith(('/api/','/recovery','/download','/web/','/__')):self.proxy()
            else:super().do_GET()
        def do_POST(self):self.proxy()
        def do_PUT(self):self.proxy()
        def do_DELETE(self):self.proxy()

    server=ThreadingHTTPServer(('127.0.0.1',args.port),Handler)
    print(f'Web UI: http://127.0.0.1:{server.server_port} → {args.logger}',flush=True)
    try:server.serve_forever()
    except KeyboardInterrupt:pass
    finally:server.server_close()


if __name__=='__main__':main()
