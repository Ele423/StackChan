FROM python:3.12-slim

ENV PYTHONDONTWRITEBYTECODE=1 \
    PYTHONUNBUFFERED=1 \
    HOST=0.0.0.0 \
    PORT=8080

WORKDIR /app

RUN useradd --create-home --shell /usr/sbin/nologin qubito

COPY server.py /app/server.py

USER qubito

EXPOSE 8080

CMD ["python3", "/app/server.py"]
